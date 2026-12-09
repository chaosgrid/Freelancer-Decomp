# Proposed Architecture Guides (Phase 2)

This document lists the candidate architecture guides for Phase 2 of the Freelancer Code Explorer. A guide is written only after the owner approves its entry.

Topics 1 to 20 are ranked in reading order by how much each helps a newcomer understand the codebase. Topics 21 to 36 follow in groups: netcode, simulation, events followed through the code, game world, and contributor workflow. The last section gives a recommended order of writing.

Written so far: topic 9 (`d3d8-to-d3d9-pipeline-rp9.md`) and the frame half of topic 10 (`scene-rendering-frame-anatomy.md`). `pipeline-test-engine-equip.md` is the build pipeline's test guide and is replaced by topic 7. Every entry lists the target audience, rough size (`S` ≈ 1–2 screens, `M` ≈ 2–4 screens, `L` ≈ 4–6 screens), prerequisite guides, main symbols, and main files. All symbol and file names match the current repository tree.

## Dependency overview (topics 1 to 20)

```
 1. Process topology & startup ──┬──> 2. DACOM component system ──┬──> 8. Virtual file system (ReadFile)
                                 │                                ├──> 9. Direct3D 8-to-9 pipeline (RP9)
                                 │                                ├──> 10. Scene rendering & materials
                                 │                                ├──> 11. Thorn cutscene scripts
                                 │                                └──> 17. Audio & streaming (SoundManager)
                                 │
                                 ├──> 3. Single-player & multiplayer RPC ──> 14. DirectPlay & list server
                                 │
                                 ├──> 4. INI loading & data-driven tables ──┬──> 5. Archetypes (Common + Client)
                                 │                                          └──> 12. Saved games & player data
                                 │
                                 └──> 6. World object hierarchy ──┬──> 7. Equipment & physics controllers
                                                                  ├──> 13. IVP physics & collision (.sur)
                                                                  ├──> 15. AI behaviors & directives
                                                                  ├──> 16. Server controllers & Content.dll
                                                                  ├──> 18. Missions & trigger state machine
                                                                  ├──> 19. Universe populators & encounters
                                                                  └──> 20. Client UI, HUD & NeuroNet
```

---

## Ranked topic list

### 1. Two processes, one codebase: startup and module wiring
- **Audience:** contributors, modders
- **Size:** M
- **Depends on:** none
- **Main symbols:** `WinMain`, `DALib::Startup`, `CFLServerApp`, `IServerImpl`, `IClientImpl`
- **Main files:** `src/Freelancer/Client/Core/Main.cpp`, `src/FLServer/FLServerApp.cpp`, `src/Engine/DALib/DALib.cpp`, `bin/DACOM.INI`, `bin/dacomsrv.ini`, `bin/freelancer.ini`

Explains how `freelancer.exe` and `FLServer.exe` share `Common.dll`, `Server.dll`, `Content.dll`, and the DACOM engine DLLs. Traces the exact startup sequence from `WinMain` / `CFLServerApp::InitInstance` through `DALib::Startup`, `[Libraries]` loading, resource DLL loading, and entering the main frame loop. Serves as the orientation map for every later guide.

### 2. The DACOM component system and `IProfileParser`
- **Audience:** contributors, modders
- **Size:** M
- **Depends on:** #1
- **Main symbols:** `ICOManager`, `CFCOManager`, `IDAComponent`, `IComponentFactory`, `IProfileParser`, `DACOM_Acquire`
- **Main files:** `src/Engine/DACOM/DACOM.cpp`, `src/Engine/DACOM/INIParser.cpp`, `src/include/DACOM/DACOM.h`, `src/include/DACOM/IIDs.h`, `src/Engine/System/SystemContainer.cpp`

Explains how Freelancer discovers, registers, aggregates, and queries engine subsystems at runtime without static links between engine DLLs. Covers CRC-keyed component factories, priority ordering, COM-style aggregation (`SystemContainer`), `FDUMP` logging hooks, and the built-in `IProfileParser` that parses `DACOM.INI` and `@include` directives.

### 3. Single player vs. multiplayer behind `IServerImpl` and `IClientImpl`
- **Audience:** contributors
- **Size:** L
- **Depends on:** #1
- **Main symbols:** `Server::IServerImpl`, `rpclocal::IServerImpl`, `IClientImpl`, `CDAPacket`, `CPacketFactory`, `CRemoteServerImpl`, `CRemoteClientProxy`
- **Main files:** `src/Network/RPCLocal/IServerImpl.cpp`, `src/Network/RPCLocal/PacketRegistry.cpp`, `src/Network/RPCLocal/Payloads.h`, `src/Network/RemoteServer/RemoteServerConnection.cpp`, `src/Network/RemoteClient/Transport.cpp`, `src/include/RPC/Packet.h`

- **Scope:** the interfaces and the packet classes only. The transport below them is topic 14; what travels over them and which side decides is topics 21 and 22. With that cut the size is M.

Shows how `freelancer.exe` and `Server.dll` communicate through the same `IServerImpl` and `IClientImpl` virtual interfaces in both modes. `StartServer` loads `Server.dll` itself in single player and `RemoteServer.dll` in multiplayer; both export the same interface. In single player, `rpclocal.dll` queues `CDAPacket` pointers in-process between the client and server threads; in multiplayer, `RemoteServer.dll` and `RemoteClient.dll` encode the same packet channels over DirectPlay while keeping retail's wire format quirks.

### 4. Data-driven loading: `INIReader` (text and BINI) and configuration files
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #2
- **Main symbols:** `INIReader`, `BINI_Header`, `FileMap`, `IProfileParser`, `StringAlloc`
- **Main files:** `src/Game/Common/INI/INIReader.cpp`, `src/Game/Common/INI/TextFile.cpp`, `src/Game/Common/Text/StringCache.cpp`, `src/include/Common/INIReader.h`

Documents the game's two INI parsers (`INIReader` for game data and saves, DACOM `IProfileParser` for engine configuration), how `INIReader` transparently handles text and binary BINI files, case-insensitive section/key matching, number and boolean parsing rules, and how interned strings are stored in `StringCache`. Directly helps modders understand why INI edits behave the way they do.

### 5. Archetypes: shared data in `Common` and client companion objects
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #4
- **Main symbols:** `Archetype::CRootArchetype`, `Archetype::CEqObjArchetype`, `Archetype::CShipArchetype`, `Archetype::CEquipmentArchetype`, `Archetype::ICliObj`, `Archetype::CCliObjArchetype`
- **Main files:** `src/Game/Common/Archetypes/Archetype.cpp`, `src/Game/Common/Archetypes/ArchetypeLoader.cpp`, `src/Game/Common/Archetypes/ArchetypeWeapons.cpp`, `src/Freelancer/Client/Common/CliArch.cpp`, `src/include/Common/Archetype.h`

Explains how static definitions from `shiparch.ini`, `solararch.ini`, `weapon_equip.ini`, and `goods.ini` are loaded once into shared `Archetype::*` records in `Common.dll` and paired on the client with `ICliObj` / `CCliObjArchetype` companions that hold meshes, LOD distances, icons, and visual effects without bloating the dedicated server.

### 6. The world object model: `CObject`, `IObjRW`, and `IObjInspect`
- **Audience:** contributors, modders
- **Size:** L
- **Depends on:** #5
- **Main symbols:** `CObject`, `CSimple`, `CEqObj`, `CShip`, `CSolar`, `IObjRW`, `IObjInspect`, `IObjInspectImpl`, `CSrvGameObject`, `CSrvShip`, `CClientShipGameobj`
- **Main files:** `src/include/Common/Object.h`, `src/include/Common/Ship.h`, `src/include/Common/IObjInspectImpl.h`, `src/Game/Common/Objects/Object.cpp`, `src/Game/Common/Objects/Ship.cpp`, `src/Game/Server/Space/SrvShip.cpp`, `src/Freelancer/Client/Space/Objects/ClientShipGameobj.cpp`

Traces the shared object inheritance hierarchy in `Common.dll` (`CObject` -> `CSimple` -> `CEqObj` -> `CShip` / `CSolar`) and how `Server.dll` (`CSrvGameObject`, `CSrvShip`) and `freelancer.exe` (`CClientShipGameobj`) attach authoritative state and visual state to the same underlying simulation object through `IObjInspect` / `IObjRW` watchers.

### 7. Equipment, hardpoints, and physics controllers
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #5, #6
- **Main symbols:** `CEquip`, `EquipManager`, `CInternalEquip`, `CExternalEquip`, `CPhysControllerEquip`, `CEEngine`, `CEPower`, `CEGun`, `CEShield`
- **Main files:** `src/include/Common/Equip.h`, `src/include/Common/EngineEquip.h`, `src/Game/Common/Equipment/Equip.cpp`, `src/Game/Common/Equipment/EEngine.cpp`, `src/Game/Common/Equipment/EGun.cpp`, `src/Game/Common/Equipment/EShield.cpp`

Explains how ships mount internal and external equipment onto model hardpoints, how `EquipManager` updates and queries items, how sub-object destruction disables attached equipment, and how propulsion equipment (`CEEngine`, thrusters, steering, strafe) registers as `PhySys::CController` instances. (Supersedes the Phase 1 pipeline test fixture.)

### 8. Virtual file systems and UTF archives (`ReadFile.dll`)
- **Audience:** modders, contributors
- **Size:** S
- **Depends on:** #2
- **Main symbols:** `CFileSystemBase`, `CUTFFileSystem`, `IFileSystem`
- **Main files:** `src/Engine/ReadFile/FileSystemBase.cpp`, `src/Engine/ReadFile/UTFFileSystem.cpp`, `src/Engine/ReadFile/UTFWalker.cpp`, `src/include/ReadFile/ReadFile.h`

Describes how `ReadFile.dll` abstracts DOS directories, in-memory buffers, and Freelancer's hierarchical `.utf` / `.cmp` / `.mat` / `.txm` / `.3db` container files behind `IFileSystem`, and how search paths resolve game data files relative to `DATA\`.

### 9. The Direct3D 8 to Direct3D 9 translation layer (`RP9.dll`)
- **Audience:** contributors
- **Size:** M
- **Depends on:** #2
- **Main symbols:** `CDirectX9`, `IRenderPipeline`
- **Main files:** `src/Engine/RP9/RP9.cpp`, `src/Engine/RP9/StateCache.cpp`, `src/Engine/RP9/Texture.cpp`, `src/Engine/RP9/Buffers.cpp`, `src/Engine/RP9/Image.cpp`, `src/Engine/RP9/Mgsdb.cpp`, `src/include/SDK/D3D8Min.h`

Details how `RP9.dll` implements the original `rp8.dll` `IRenderPipeline` contract on top of Direct3D 9 and Windows Imaging Component without requiring the legacy DirectX 8 SDK. Covers render-state and sampler-state translation, `ZBIAS` to `DEPTHBIAS` conversion, display mode enumeration, widescreen interaction, and hardware quirk overrides from `FLConfigDatabase.txt`.

### 10. Scene rendering: `EngBase`, `RendComp`, `Shading`, `FLMaterials`, and `Alchemy`
- **Audience:** contributors, modders
- **Size:** L
- **Depends on:** #2, #8, #9
- **Main symbols:** `CRenderManager`, `AlchemyImpl::CAlchemy`, `CEngineObject`
- **Main files:** `src/Engine/RendComp/RenderManager.cpp`, `src/Engine/Shading/MaterialBatcher.cpp`, `src/Engine/Shading/TextureLibrary.cpp`, `src/Engine/FLMaterials/`, `src/Engine/Alchemy/Alchemy.cpp`, `src/Engine/EngBase/`

- **Scope:** the frame's stages and draw calls are written (`scene-rendering-frame-anatomy.md`). Open: the material half, as its own guide of size M: `Shading` libraries, `[MaterialMap]` matching, `FLMaterials` appearances, and how a modder's texture or material reaches a draw call.

Walks through how a compound ship or space scene reaches the screen: `EngBase` instances and hardpoint transforms, `RendComp` LOD selection and `VMesh`/`TriMesh` submission, `Shading` texture/material libraries and `[MaterialMap]` matching, `FLMaterials` appearances, and `Alchemy` particle/beam effects (`.ale`).

### 11. Thorn cutscene and room scripting (`Thorn.dll` and Lua 3.2)
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #2, #8
- **Main symbols:** `CScriptEngine`, `ThornScene`, `CThornEntity`
- **Main files:** `src/Engine/Thorn/ScriptEngine.cpp`, `src/Engine/Thorn/ThornScene.cpp`, `src/Engine/Thorn/ThornLuaLoadParser.cpp`, `src/Engine/Thorn/ThornEventPlayback.cpp`, `src/Engine/Thorn/SplinePath.cpp`, `src/Freelancer/Client/GameFlow/Thorn/`

Explains how `.thn` scripts drive main-menu backgrounds, base rooms, and story cutscenes: executing Lua 3.2 text or bytecode into the shared module VM, translating `entities` and `events` tables into native C++ scene objects, binding external DACOM controls via `QueryInterface`, and playing back timed events and spline paths in C++.

### 12. Saved games, player accounts, and character persistence
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #4, #6
- **Main symbols:** `PlayerDB`, `PlayerData`, `CPlayerAccount`
- **Main files:** `src/Game/Server/PlayerDB.cpp`, `src/Game/Server/CharacterFile.cpp`, `src/Game/Server/Account.cpp`, `src/Game/Common/Core/PlayerAccount.cpp`, `src/Game/Content/Core/GameSupport.cpp`

Covers single-player `.fl` saves and multiplayer account folders: `FLS1` XOR obfuscation, `NewPlayer.fl` and `MPNewCharacter.fl` templates, how `Server.dll` and `Content.dll` cooperate via controller messages `4`/`5`/`0x40`/`0x41` to serialize `[Player]`, `[mPlayer]`, `[StoryInfo]`, reputation, and equipment, and where save-file fields live in code.

### 13. Physics simulation and `.sur` collision hulls (`PhySys` and IVP)
- **Audience:** contributors, modders
- **Size:** M
- **Depends on:** #6, #7
- **Main symbols:** `PhySys::CController`, `PhySys::CPhantom`, `CStarSystem`
- **Main files:** `src/Game/Common/Physics/PhySys.cpp`, `src/Game/Common/Physics/PhyArch.cpp`, `src/Game/Common/Physics/Collision.cpp`, `src/Game/Common/Physics/RemotePhysics.cpp`, `src/Game/Common/Physics/Spatial.cpp`

- **Scope:** the step timing (the multiplayer accumulator, one step per frame in single player) belongs to topic 25 and is only referenced here.

Explains the `PhySys` facade over Ipion Virtual Physics (IVP): loading precompiled convex hulls from `.sur` files, creating default pyramid/box shapes through `qhull`, stepping rigid bodies and `CController` plugins, spatial BSP/sphere queries, phantom trigger volumes, and dead-reckoned physics updates for remote ships.

### 14. DirectPlay 8 transport, zlib compression, and the list server
- **Audience:** contributors
- **Size:** M
- **Depends on:** #3
- **Main symbols:** `CDPClient`, `CDPServer`, `CDPClientProxy`, `CGunWrapper`
- **Main files:** `src/Engine/DALib/DPClient.cpp`, `src/Engine/DALib/DPServer.cpp`, `src/Engine/DALib/DPNetCodec.cpp`, `src/Network/GunDll/`, `src/ListServer/`

Traces the network stack beneath `RemoteClient.dll` and `RemoteServer.dll`: DirectPlay 8 sessions in `DALib.dll`, message coalescing and one-shot zlib block compression (`DPNetCodec`), IPv6 enumeration filtering on modern Windows, server registration and browsing via `gundll.dll`, and the port's standalone `listserver.exe`.

### 15. AI behaviors, ideas, and directive queues
- **Audience:** modders, contributors
- **Size:** L
- **Depends on:** #6, #7, #13
- **Main symbols:** `IBehaviorManager`, `CBehavior`, `CShip`
- **Main files:** `src/Game/Common/AI/IBehaviorManager.cpp`, `src/Game/Common/AI/DirectiveOps.cpp`, `src/Game/Common/AI/Personality.cpp`, `src/Game/Common/AI/ObstacleAvoidance.cpp`, `src/Game/Common/AI/Behaviors/`, `src/Game/Common/AI/Ideas/`

- **Scope:** the pilot personality keys (`pilots_population.ini`, `pilots_story.ini`) and what each one changes in flight are a second guide of size S for modders, anchored on `src/Game/Common/AI/Personality.cpp` and the idea classes.

Explains how NPC ships fly and fight: pilot personalities loaded from `pilots_population.ini` and `pilots_story.ini`, directive queues pushed by `Server.dll` and `Content.dll`, active `CBehavior` states (`Dock`, `Goto`, `Evade`, `Strafe`, `Follow`, `Formation`, `InstantTradeLane`), low-level steering `Ideas`, raycast obstacle avoidance, and weapon lead computation.

### 16. Server world simulation and `Content.dll` controller dispatch
- **Audience:** contributors, modders
- **Size:** M
- **Depends on:** #3, #6
- **Main symbols:** `CStarSystem`, `IDLL`, `CContentBase`, `Server::IServerImpl`
- **Main files:** `src/Game/Server/Dlls.cpp`, `src/Game/Server/Space/StarSystem.cpp`, `src/Game/Server/Space/IServerS.cpp`, `src/Game/Content/Core/ContentMessageRouter.cpp`, `src/Game/Content/Core/GameSupport.cpp`, `src/include/Server/ControllerMessages.h`

Shows how `Server.dll` decouples world simulation from campaign and world logic: loading `[Initial SP DLLs]` / `[Initial MP DLLs]` from `freelancer.ini` via `CreateInstance`, priority-ordered `IDLL` controller queues, heartbeat ticks (`0x20`), and broadcast/targeted message dispatch (`0x00..0x41` from Server, `0x1000+` inside Content).

### 17. Audio playback, 3D sound effects, and voice streaming
- **Audience:** modders, contributors
- **Size:** S
- **Depends on:** #2, #8
- **Main symbols:** `CSoundManager`
- **Main files:** `src/Engine/SoundManager/SoundManager.cpp`, `src/Engine/SoundStreamer/SoundStreamer.cpp`, `src/Freelancer/Client/Common/Audio/`, `src/include/SoundManager/AcmMp3Driver.h`

Explains how 2D UI sounds, 3D spatial effects (`SoundManager.dll`), and streamed music/speech (`SoundStreamer.dll`) run over DirectSound and Windows ACM MP3 decoding, including the modern-Windows Fraunhofer `(decode only)` codec match and `[SoundManager]` keys in `DACOM.INI`.

### 18. Story missions, random missions, and trigger state machines
- **Audience:** modders, contributors
- **Size:** L
- **Depends on:** #4, #15, #16
- **Main symbols:** `CMissionObject`, `CRandomMissionGenerator`, `CContentBase`
- **Main files:** `src/Game/Content/Missions/StoryMissions.cpp`, `src/Game/Content/Missions/MissionObject.cpp`, `src/Game/Content/Missions/MissionCnd.cpp`, `src/Game/Content/Missions/MissionAct.cpp`, `src/Game/Content/RandomMissions/RandomMissionGen.cpp`, `src/Game/Content/RandomMissions/RandomMissionVignette.cpp`

- **Split:** two guides of size M, since `Missions/` and `RandomMissions/` share almost no code. 18a: story missions and the trigger state machine (`Cnd_*`, `Act_*`, mission INI). 18b: random missions (job board offers, vignette trees, difficulty and payment).

Documents how `StoryLauncher` and `Story` advance campaign chapters (`Mission_01a` through `Mission_13`), how mission INI `[Trigger]` conditions (`Cnd_*`) and actions (`Act_*`) evaluate each tick, and how job-board random missions (`DestroyMission`) select and instantiate vignette decision trees from `mbases.ini`.

### 19. Universe systems, zones, and space/base populators
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #4, #16
- **Main symbols:** `CSystemInfo`, `CContentBase`
- **Main files:** `src/Game/Common/Universe/Universe.cpp`, `src/Game/Common/Universe/Zone.cpp`, `src/Game/Content/Encounters/RandomEncounters.cpp`, `src/Game/Content/SpaceSupport/DockQueues.cpp`, `src/Game/Content/Bases/BaseDB.cpp`, `src/Game/Content/Bases/GenericScripts.cpp`

Explains how star systems, zones, jump gates, and bases are loaded from `universe.ini` and `mbases.ini`, how `SpacePop` evaluates three-ring zone density to spawn encounter formations, how `SpaceSupport` manages docking queues and trade lanes, and how `BasePop` populates bar rooms with NPCs and rumors.

### 20. Client interface: `CWinControl`, `CWin3D`, HUD, and NeuroNet
- **Audience:** contributors, modders
- **Size:** M
- **Depends on:** #6, #9, #10
- **Main symbols:** `CWinControl`, `CWin3D`
- **Main files:** `src/Freelancer/Client/Interface/WinControl.cpp`, `src/Freelancer/Client/Interface/Win3D.cpp`, `src/Freelancer/Client/Interface/UIPage/UIPageDesc.cpp`, `src/Freelancer/Client/Space/HUD/HUD_Core.cpp`, `src/Freelancer/Client/Core/Widescreen.h`, `src/Freelancer/Client/Space/HUD/WidescreenHUDShiftScope.cpp`

- **Split:** three guides. 20a (M): the window framework: `CWin3D`, `CWinControl`, the registry and picking (`Win3DPick`), UI pages, widescreen layout. 20b (M): the space HUD: target, contact and maneuver panels, reticle and lead indicator. 20c (S): the nav map (`src/Freelancer/Client/NeuroNet/NavMap/`). The trade screens are part of topic 29.

Covers the client's 2D/3D window hierarchy (`CWinControl`, `CWin3D`), INI-described UI pages (`UIPageDesc`), space HUD widgets (`HUD_Core`, target/contact/maneuver panels), NeuroNet dialogs, and how the port implements Hor+ widescreen cameras and edge-aligned corner HUD shifting while keeping UI layout in 4:3 coordinates.

---

## Additional topics

### Netcode

### 21. Ship state on the wire: object updates and dead reckoning
- **Audience:** contributors, server operators
- **Size:** M
- **Depends on:** #3, #13
- **Main symbols:** `ClientObjDB_UpdateRemotePhysics`, `CRemotePhysicsSimulation::CheckForSync`, `CDeadReckonedVector::AddSample`, `IServerImpl::SPObjUpdate`, `CStarSystem::SPObjUpdate`, `CObserver::Update`, `HasBandwidth`
- **Main files:** `src/Freelancer/Client/Space/Objects/ClientObjDB.cpp`, `src/Game/Common/Physics/RemotePhysics.cpp`, `src/Game/Common/Physics/DeadReckonedVector.cpp`, `src/Game/Server/Space/IServerS.cpp`, `src/Game/Server/Space/StarSystem.cpp`, `src/Game/Server/Space/Observer.cpp`, `src/Freelancer/Client/Space/IClientS.cpp`

Follows a ship's position from one cockpit to the other screens. The client sends its own ship's state only when the prediction both sides share is off by more than a tolerance, plus a heartbeat whose interval doubles. The server keeps one `CObserver` per player; it decides which objects that player sees and sends their updates by the same test, oldest first, and holds them back while the send queue is full. Between updates each side extrapolates from the last three samples. The newest sample counts as "now", so a remote object is drawn one transit time behind its owner's view.

### 22. Who decides what: client and server authority
- **Audience:** contributors, server operators
- **Size:** L
- **Depends on:** #3, #21
- **Main symbols:** `IServerImpl::FireWeapon`, `IServerImpl::SPMunitionCollision`, `IServerImpl::SPObjCollision`, `CSrvGun::FireUnchecked`, `CStarSystem::MunitionCollision`, `CSrvBullet::OnCollision`, `CSrvGuided::OnCollision`, `CClientBeamGameobj::ReportCollisionToServer`, `CClientGuidedGameobj::ReportCollisionToServer`, `IServerImpl::ReqSetCash`
- **Main files:** `src/Game/Server/Space/IServerS.cpp`, `src/Game/Server/Space/ServerEquip.cpp`, `src/Game/Server/Space/StarSystemObjects.cpp`, `src/Game/Server/Space/Guided.cpp`, `src/Game/Server/Space/SrvGameObject.cpp`, `src/Freelancer/Client/Space/Objects/Munition.cpp`, `src/Freelancer/Client/Space/Objects/GameObj.cpp`, `src/Game/Server/IServerImpl.cpp`, `docs/network_hardening.md`

A table of every gameplay decision with the side that makes it, the call that carries it and the check on the receiving side. A player's ship is moved by its own client; the server follows the samples. A player's gun shots exist only on clients: the shooter's client detects the hit and reports it, and the server applies the damage. NPC shots are server objects resolved on the server against its copy of each ship. Missiles are always server objects; a hit on a player ship is reported by that player's client. Collisions between a player and an NPC are decided once on each side. Cash, cargo and equipment changes on a base are requests the server applies. The second half shows where this split causes trouble: targets drawn one transit time late on the side that tests the hit, values the server accepts unchecked, and the cases `docs/network_hardening.md` lists as not covered.

### Simulation

### 23. One frame, one tick: main loops, time and the physics step
- **Audience:** contributors
- **Size:** M
- **Depends on:** #1, #13
- **Main symbols:** `WinMain`, `TickClientFrame`, `TickClientFrameTimer`, `CFLServerApp`, `WaitForServerRunPermission`, `Timing::UpdateGlobalTime`, `CStarSystem::Update`, `CPhysicalSystem::Update`, `CSrvGuided::Seek`
- **Main files:** `src/Freelancer/Client/Core/Main.cpp`, `src/Freelancer/Client/Core/FrameTick.cpp`, `src/Freelancer/Client/Core/FrameTimer.cpp`, `src/FLServer/FLServerApp.cpp`, `src/Game/Common/Core/Timing.cpp`, `src/Game/Common/Physics/PhysicalSystem.cpp`, `src/Game/Server/Space/StarSystem.cpp`, `src/Game/Server/Space/Guided.cpp`

What runs in what order in one client frame and one server tick, and where time comes from. Covers the client's frame timer and frame cap, the in-process server tick in single player, the `FLServer.exe` loop with its sleep and the run-permission events shared by all Freelancer processes of a session, the global game time, and the physics step: one per frame in single player, on a multiplayer server only after more than 5.1 ms have built up. Shows what depends on frame time as a result, with guided weapon steering as the worked example.

### 24. Damage, fuses and destruction
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #6, #7
- **Main symbols:** `DamageList`, `CSrvEqObj::ApplyDamageList`, `CSrvEqObj::DamageHull`, `CSrvEqObj::DamageShield`, `CSrvEqObj::DamageGroup`, `CFuse`, `CServerFuse`, `CClientFuse`, `CSrvLoot`
- **Main files:** `src/include/Common/DamageList.h`, `src/Game/Server/Space/SrvEqObjDamage.cpp`, `src/Game/Server/ServerFuse.cpp`, `src/Freelancer/Client/Space/Effects/ClientFuse.cpp`, `src/Freelancer/Client/Space/Effects/Action_Explode.cpp`, `src/Game/Server/Space/SrvLoot.cpp`, `src/include/Common/Fuse.h`

How a hit becomes damage and a kill. A `DamageList` carries entries for hull, shield, equipment and collision groups; the server applies it, tells the clients, and starts fuses when thresholds are crossed. Fuses (`fuse.ini`) run on both sides: the server part destroys groups and equipment and ends the ship, the client part plays effects. Ends with what a destroyed ship leaves behind: loot and wreck pieces.

### Events followed through the code

### 25. A shot from trigger to hit: launchers, projectiles and beams
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #7, #22, #24
- **Main symbols:** `CELauncher`, `CEGun`, `CSrvEqObj::FireWeapons`, `CSrvGun::Fire`, `CMunition`, `CBeam`, `CGuided`, `CSrvGuided`, `CSrvMine`
- **Main files:** `src/include/Common/ELauncher.h`, `src/include/Common/Projectile.h`, `src/Game/Server/Space/ServerEquip.cpp`, `src/Game/Server/Space/SrvEqObj.cpp`, `src/Game/Server/Space/Guided.cpp`, `src/Game/Server/Space/SrvMine.cpp`, `src/Game/Server/Space/SrvCounterMeasure.cpp`, `src/Freelancer/Client/Space/Effects/CliLauncher.cpp`, `src/Freelancer/Client/Space/Effects/BeamEffect.cpp`, `src/Freelancer/Client/Space/Objects/Munition.cpp`

One sequence diagram per weapon kind (gun, missile, mine, countermeasure) from the fire key or the NPC's decision to the hit: power and refire checks, the projectile's creation on each side, its flight, the collision test, and the hand-over to topic 24. Uses the `weapon_equip.ini` keys a modder edits as the thread.

### 26. Joining a multiplayer game: from the server list to launch
- **Audience:** contributors, server operators
- **Size:** M
- **Depends on:** #3, #12, #14
- **Main symbols:** `StartServer`, `CLoginMgr`, `CDPClient`, `CDPServer`, `PlayerDB`, `CPlayerAccount`
- **Main files:** `src/Freelancer/Client/Network/ServerConnect.cpp`, `src/Freelancer/Client/Network/ConnectFlow.cpp`, `src/Freelancer/Client/Network/ConnectHandshake.cpp`, `src/Freelancer/Client/Network/LoginMgr.cpp`, `src/Game/Server/Account.cpp`, `src/Game/Server/PlayerDB.cpp`, `src/Game/Server/CharacterFile.cpp`, `src/Network/GunDll/`

A sequence diagram of a connection: list server query, DirectPlay connect, account login, character list, character create and select, entering the base, and launch into space, with the calls and packets of each step and the account files the server reads and writes.

### 27. Docking, launching, jump gates and trade lanes
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #15, #16, #19
- **Main symbols:** `HandleDockRequest`, `CheckDockPermission`, `HandleTradelaneRequest`, `CAction_Land`, `CAction_JumpOut`, `IServerImpl::Dock`
- **Main files:** `src/Game/Content/SpaceSupport/DockQueues.cpp`, `src/Game/Content/SpaceSupport/DockLaunchQueue.cpp`, `src/Game/Content/SpaceSupport/TradelaneRequests.cpp`, `src/Game/Content/SpaceSupport/GateLocks.cpp`, `src/Freelancer/Client/Space/ActionLand.cpp`, `src/Freelancer/Client/Space/Cameras/DockingCamera.cpp`, `src/Freelancer/Client/Space/Effects/JumpEffect.cpp`, `src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp`, `src/Game/Server/Space/IServerS.cpp`

Follows a dock request: permission by reputation and gate locks, the queue and the terminal, the docking behavior and camera, entering the base or the next system; then the reverse for launch. Covers trade lane rides and the formation rules at docks. Names the INI keys that define docking points.

### Game world

### 28. Bases on the ground: rooms, characters and hotspots
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #11, #19
- **Main symbols:** `BaseData`, `BaseDB`, `CRoomRuntime`, `CCharacterObject`, `CRoomCamera`, `CDeformable`
- **Main files:** `src/Game/Common/Bases/BaseData.cpp`, `src/Game/Common/Bases/RoomData.cpp`, `src/Game/Server/GF/BaseDB.cpp`, `src/Freelancer/Client/GameFlow/LocationController.cpp`, `src/Freelancer/Client/GameFlow/RoomControl.cpp`, `src/Freelancer/Client/GameFlow/CharacterObject.cpp`, `src/Freelancer/Client/GameFlow/Hotspot.cpp`, `src/Engine/Deformable2/Deformable.cpp`

How a base room is built from `mbases.ini` and the room INI files: the server's `BaseDB` with characters, mission vendors and news, the client's room runtime with its Thorn script, hotspots and the nav bar, and the animated characters of `Deformable2.dll`.

### 29. Economy and trading
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #5, #22
- **Main symbols:** `MarketGoodInfo`, `BaseData`, `BaseDataList`, `IServerImpl::GFGoodBuy`, `IServerImpl::ReqAddItem`, `IServerImpl::ReqSetCash`
- **Main files:** `src/Game/Common/Bases/BaseData.cpp`, `src/include/Common/BaseData.h`, `src/Freelancer/Client/NeuroNet/Economy/BaseMarket.cpp`, `src/Freelancer/Client/NeuroNet/Economy/NNTrade.cpp`, `src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp`, `src/Freelancer/Client/NeuroNet/Economy/NNShipTrader.cpp`, `src/Game/Server/IServerImpl.cpp`

How `goods.ini` and the `market_*.ini` files become prices on a base, how the trade, equipment and ship dealer screens compute a purchase, and which calls change cash, cargo and mounted equipment on the server.

### 30. Reputation and factions
- **Audience:** modders, contributors
- **Size:** S
- **Depends on:** #6, #16
- **Main symbols:** `Reputation::Vibe::GetAffiliation`, `Reputation::Vibe::GetGroupFeelingsTowards`, `Reputation::Vibe::AdjustAttitude`
- **Main files:** `src/Game/Common/Reputation/Reputation.cpp`, `src/Game/Common/Reputation/Vibe.cpp`, `src/Game/Content/NPCs/CombatReputation.cpp`, `src/Game/Content/NPCs/FactionProps.cpp`, `src/Game/Server/PubReputation.cpp`, `src/include/Common/Reputation.h`

How every object carries a reputation record, how attitude between two objects is computed from group feelings, what changes it (kills, missions, the empathy table), and how the result reaches NPC behavior, dock permission and the HUD colours.

### 31. Text, infocards and localisation
- **Audience:** modders, contributors
- **Size:** S
- **Depends on:** #1
- **Main symbols:** `FmtStr`, `RenderDisplayList`
- **Main files:** `src/Game/Common/Text/FmtStr.cpp`, `src/Game/Common/Text/RenderDisplayList.cpp`, `src/Game/Common/Text/RDLNodes.cpp`, `src/Game/Common/Text/XMLReader.cpp`, `src/Game/Common/Text/BinaryRDLReader.cpp`, `src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp`

How string and infocard ids resolve to the resource DLLs, how `FmtStr` builds sentences with substituted names and numbers, and how the rich text of an infocard is parsed into a display list and laid out.

### 32. Space environment: asteroid fields, nebulae and the star sphere
- **Audience:** modders, contributors
- **Size:** M
- **Depends on:** #10, #19
- **Main symbols:** `AsteroidBand`, `CliAsteroid`, `CNebulaEffect`
- **Main files:** `src/Freelancer/Client/Space/Environment/AsteroidBand.cpp`, `src/Freelancer/Client/Space/Environment/CliAsteroid.cpp`, `src/Freelancer/Client/Space/Environment/NebulaEffect.cpp`, `src/Freelancer/Client/Space/Environment/NebulaClouds.cpp`, `src/Freelancer/Client/Space/Environment/StarSphere.cpp`, `src/Freelancer/Client/Space/Environment/SpaceDust.cpp`, `src/Game/Common/Universe/Zone.cpp`, `src/Game/Server/Space/SrvAsteroid.cpp`

How a zone with an asteroid or nebula INI becomes what the player flies through: cube-tiled asteroids and billboards, exclusion zones, dynamic and minable asteroids on the server, nebula fog, clouds and exterior shells, lightning, dust and the star sphere.

### 33. Cameras and flight controls
- **Audience:** modders, contributors
- **Size:** S
- **Depends on:** #6
- **Main symbols:** `CSpaceCamera`, `CThirdPersonCamera`, `OnMouseFlightRawMessage`, `SetPlayerAfterburner`
- **Main files:** `src/Freelancer/Client/Space/PlayerBehavior.cpp`, `src/Freelancer/Client/Space/Cameras/SpaceCamera.cpp`, `src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp`, `src/Freelancer/Client/Space/Cameras/TurretCamera.cpp`, `src/Freelancer/Client/Common/Mouse.cpp`, `src/Freelancer/Client/Core/Widescreen.cpp`

How mouse and keys become steering, throttle and strafe on the player's ship, and how the chase, cockpit, turret, docking and death cameras follow it, with the `cameras.ini` keys and the widescreen field-of-view rule.

### 34. NPC comms and voice lines
- **Audience:** modders
- **Size:** S
- **Depends on:** #15, #17
- **Main symbols:** `pub::SpaceObj::SendComm`
- **Main files:** `src/Game/Content/Comms/Gcs.cpp`, `src/Game/Content/Comms/GcsConversations.cpp`, `src/Game/Content/Comms/GcsLines.cpp`, `src/Game/Content/Comms/Voices.cpp`, `src/Freelancer/Client/Common/Audio/Voice.cpp`

How the chatter between ships, bases and the player is chosen and assembled from voice profile lines, and how a comm reaches the client's comm window and the speech stream.

### Contributor workflow

### 35. Where the port differs from the original
- **Audience:** contributors, modders
- **Size:** S
- **Depends on:** #1
- **Main symbols:** none
- **Main files:** `docs/deviations.md`, `docs/retail_bugs_fixed.md`, `docs/retail_bugs_kept.md`, `docs/network_hardening.md`, `docs/hd_edition.md`, `docs/substitutions.md`

A map of the deliberate differences with a link to the code of each: the Direct3D 9 renderer, widescreen, the replaced third-party parts, the fixed and the kept defects, and the hardened network input.

### 36. Testing with the `fl_probe` harness
- **Audience:** contributors
- **Size:** S
- **Depends on:** #1, #23
- **Main symbols:** none
- **Main files:** `tools/harnesses/README.md`, `tools/harnesses/fl_probe/fl_probe.cpp`, `tools/harnesses/fl_probe/runner.py`, `tools/harnesses/fl_probe/scenarios/`

How a scenario drives the game: the injected probe, its steps and control lookup, the virtual clock, the trace and the network guard, and how to write a scenario that checks one change.

---

## Recommended order of writing

1. Orientation: #1, #3 (cut as noted), #23.
2. Netcode: #21, #22, then #14.
3. One event each: #25 with #24, #27, #26.
4. For modders: #4, #5, #7, #29, #30, #18a.
5. The rest by demand.
