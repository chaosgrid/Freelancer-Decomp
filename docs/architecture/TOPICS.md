# Proposed Architecture Stories (Phase 2)

This document lists 20 candidate architecture stories for Phase 2 of the Freelancer Code Explorer. No story will be written until the owner reviews and approves the list.

Topics are ranked in reading order by how much each helps a newcomer understand the codebase. Every entry lists the target audience, rough size (`S` ≈ 1–2 screens, `M` ≈ 2–4 screens, `L` ≈ 4–6 screens), prerequisite stories, main symbols, and main files. All symbol and file names match the current repository tree.

## Dependency overview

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

Explains how `freelancer.exe` and `FLServer.exe` share `Common.dll`, `Server.dll`, `Content.dll`, and the DACOM engine DLLs. Traces the exact startup sequence from `WinMain` / `CFLServerApp::InitInstance` through `DALib::Startup`, `[Libraries]` loading, resource DLL loading, and entering the main frame loop. Serves as the orientation map for every later story.

### 2. The DACOM component system and `IProfileParser`
- **Audience:** contributors, modders
- **Size:** M
- **Depends on:** #1
- **Main symbols:** `ICOManager`, `CFCOManager`, `IDAComponent`, `IComponentFactory`, `IProfileParser`, `DACOM_Acquire`
- **Main files:** `src/Engine/DACOM/DACOM.cpp`, `src/Engine/DACOM/INIParser.cpp`, `src/include/DACOM/DACOM.h`, `src/include/DACOM/IIDs.h`, `src/Engine/System/System.cpp`

Explains how Freelancer discovers, registers, aggregates, and queries engine subsystems at runtime without static links between engine DLLs. Covers CRC-keyed component factories, priority ordering, COM-style aggregation (`SystemContainer`), `FDUMP` logging hooks, and the built-in `IProfileParser` that parses `DACOM.INI` and `@include` directives.

### 3. Single player vs. multiplayer behind `IServerImpl` and `IClientImpl`
- **Audience:** contributors
- **Size:** L
- **Depends on:** #1
- **Main symbols:** `Server::IServerImpl`, `rpclocal::IServerImpl`, `IClientImpl`, `CDAPacket`, `CPacketFactory`, `CRemoteServerImpl`, `CRemoteClientProxy`
- **Main files:** `src/Network/RPCLocal/IServerImpl.cpp`, `src/Network/RPCLocal/PacketRegistry.cpp`, `src/Network/RPCLocal/Payloads.h`, `src/Network/RemoteServer/RemoteServer.cpp`, `src/Network/RemoteClient/Transport.cpp`, `src/include/RPC/Packet.h`

Shows how `freelancer.exe` and `Server.dll` communicate through the same `IServerImpl` and `IClientImpl` virtual interfaces in both modes. In single player, `rpclocal.dll` queues `CDAPacket` pointers in-process between the client and server threads; in multiplayer, `RemoteServer.dll` and `RemoteClient.dll` encode the same packet channels over DirectPlay while keeping retail's wire format quirks.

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
- **Main files:** `src/Engine/ReadFile/FileSystemBase.cpp`, `src/Engine/ReadFile/UTFFileSystem.cpp`, `src/Engine/ReadFile/UTFWalker.cpp`, `src/include/ReadFile/FileSys.h`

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

Covers the client's 2D/3D window hierarchy (`CWinControl`, `CWin3D`), INI-described UI pages (`UIPageDesc`), space HUD widgets (`HUD_Core`, target/contact/maneuver panels), NeuroNet dialogs, and how the port implements Hor+ widescreen cameras and edge-aligned corner HUD shifting while keeping UI layout in 4:3 coordinates.
