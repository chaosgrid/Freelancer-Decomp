# Server stack: Server.dll, rpclocal, RemoteServer/RemoteClient, FLServer

In Freelancer the client and the game logic talk through two abstract interfaces:

- `IServer` (client to server): 92 methods plus `PushToServer`.
- `IClient` (server to client): 126 slots.

Single player runs the server in the same process. The network game plays the same calls over DirectPlay 8.

This page describes the five modules that make this work and how they are connected. The packet protocol is in [rpclocal.md](rpclocal.md). The page is meant for anyone who works on the single-player campaign, the network mode or the dedicated server.

Slots, argument layouts and addresses in the original are in the `src/include/` headers and in the comments at the functions. The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).

| Module | Sources | Role |
|--------|---------|------|
| `Server.dll` | `src/Server/` | Game logic: players, ships, bases, missions, `pub::*` for Content |
| `rpclocal.dll` | `src/rpclocal/` | SP local transport: the `IServer` proxy for the client and the `IClient` proxy for the server, packets in queues |
| `RemoteServer.dll` | `src/RemoteServer/` | Loaded by the **client**: `IServer` over DirectPlay (from the client's point of view, the "remote server") |
| `RemoteClient.dll` | `src/RemoteClient/` | Loaded by the **server**: `IClient`/`IChatClient` over DirectPlay (remote clients) |
| `FLServer.exe` | `src/FLServer/` | MFC shell of the dedicated server |

The DLL names can mislead: `RemoteServer` is on the client side and `RemoteClient` is on the server side. In the original both are built from one code base (`Network\FLServerPacketHandler.cpp`) with complementary sets of `#define`s. The port has a source directory for each. The shared codecs are in `src/RemoteCommon/` and are compiled into both DLLs as separate units, with one version of each decoder for both. Where the two original copies differ, the port takes the copy of the DLL that decodes the packet, and the allocation tests of `RemoteClient`'s copies everywhere. Neither is a DACOM component (they are not registered in `COManager`). Both are ordinary DLLs with exports.

## Server.dll

`Server.dll` exports `GetServerInterface()` (the global `IServerImpl`), `GetChatServerInterface()` and about 270 named symbols (`SERVER_API`, defined by the `SERVER_EXPORTS` macro; there is no `.def` file).

Content.dll imports about two hundred `pub::` symbols from Server: object creation, players, market, sound, AI, controllers, phantoms and player groups. They connect the game logic to the mission scripts.

Game objects and databases (`PlayerDB`, `CObject`/`CEqObj`/`CShip`, `DataConfig`, `Reputation`, timers) are in `Common.dll`, and Server imports them. The port's headers for them are `src/include/server_*.h` and `server_pub*.h`. Details are in [common.md](common.md).

`IServerImpl::Startup(SStartupInfo)` does the following:

1. It initialises timing and `PlayerDB` (maximum players, single-player flag).
2. It calls `DataConfig::startup`, which reads `freelancer.ini` and its `[Initial SP DLLs]` section, and loads the Content modules (GameSupport, SpaceSupport, BaseSupport and others).
3. It calls slot 10 of `IClient`. In rpclocal this loads the exe and fetches the real `IClient`. It must return `true`.

Important fields of `SStartupInfo` (size `0x214`): `+0x000` module path (`0x104` bytes), `+0x208` maximum players, `+0x210` `bAllowPvp` and `+0x211` `bAllowNewPlayers`. The server uses them for damage between players and for account creation.

`Update` in Server is only a heartbeat. `ElapseTime` pushes the physics.

Initial state in single player: `Restart.fl` is assembled from the `NewPlayer.fl` template next to the exe and the `initialworld.ini` of the current `DATA`. It is then reused. Changing the DATA set does not recreate it. Jump-hole locks are stored in `[locked_gates]` and `[mPlayer]` and belong to a particular set of missions. Static objects are indestructible because of their `SUBOBJ_ID_ROOT` hull, which comes from `CEqObj::inst_to_subobj_id`.

## Single player: how the client connects to the server

```
freelancer.exe  (server_connect.cpp)
  LoadLibrary("rpclocal.dll")  -> GetServerInterface() -> IServerImpl (rpclocal)
  IServer::Startup(SStartupInfo)                     [rpclocal]
    remembers the exe path from SStartupInfo (+0x000)
    LoadLibrary("Server.dll") -> GetServerInterface / GetChatServerInterface
    copies 0x214 bytes of SStartupInfo, replaces the first 0x104 bytes with the path of rpclocal.dll
    Server::Startup(copy)                            [Server.dll]
      Server does LoadLibrary(ModulePath) = rpclocal.dll,
      GetProcAddress("GetClientInterface") -> rpclocal IClient (126 slots)
      IClient slot 10: LoadLibrary(exe path) -> GetProcAddress("GetClientInterface")
                       -> the client's real IClient
    creates the packet serialiser and registers the types
  IServer::Login / CharacterSelect / ... -> channel 3 packets -> Server.dll
  every frame: IServer::Update, ElapseTime
```

What follows from this:

1. Both the exe and rpclocal export `GetClientInterface`. This is intended.
2. `ModulePath` is at offset `+0x000`.
3. The `rpclocal` of the original must not be mixed with the port's `Server`. Both must be loaded from the same directory (`bin\`). A name that is not found must fail with an error, without a fallback to another folder.
4. If slot 10 of `IClient` does not return `true`, the connection fails.

`IServerImpl::Update` (rpclocal) does these steps each frame:

1. `GiveServerRunPermission`.
2. It drains the server's packet queue to the client. `HandlePacket` calls the slots of the real `IClient`.
3. `WaitForClientRunPermission`.
4. It updates the client proxy and drains the client's queue to the server.

`ElapseTime` is a direct tail jump into `IServerImpl::ElapseTime` of Server.dll. The run permissions (`Give…`/`Wait…RunPermission`) are ordinary imports from `Common.dll`.

## rpclocal and the protocol

Details are in [rpclocal.md](rpclocal.md). rpclocal is a two-way RPC proxy. Almost every `IServerImpl` method serialises the call into a `CDAPacket` (channel 1 or 3) and puts a pointer into a queue. The rpclocal `IClient` slots do the same in channel 2. Inside the process the packets are not turned into bytes, because the queue holds pointers. Only the network transport needs the codecs.

## Network mode: RemoteServer and RemoteClient

**Client to server.** `RemoteServer.dll` exports `Server`, a derived `IServerImpl` with 93+1 slots.

- An outgoing call (`FireWeapon` and the like) picks the packet type in the serialiser (channel and opcode), fills in the fields and sends it through `CDPClient::Send` (DALib, DirectPlay 8).
- The per-frame `Update` runs `GiveServerRunPermission`, then `CDPClient::DispatchMsgs(100)`, then `WaitForClientRunPermission`.
- A received buffer starts with a two-byte header (opcode, then channel). The receiver creates a packet of the required type and decodes it. It calls `HandlePacket`, which frees the packet and invokes a slot of `Client` (the `IClient` from `freelancer.exe`).
- `CDPClient` (`0x90` bytes) is the client DP8 session. It holds two message queues (incoming, and the working queue of the frame), the application GUID, a list of connection attempts, and the `OnReceive`, `OnConnect` and `OnDisconnect` handlers.

**Server to client.** `RemoteClient.dll` exports `Client` and the administrative API.

- `Startup` creates `CDPServer`, starts hosting, and registers the COMMON, SERVER and CLIENT types. Each stage runs only if the previous one succeeded.
- A connection takes the first free slot (player identifiers 1–128 are not the DirectPlay `PlayerId`), sends `CONNECTRESPONSE` and notifies the local `Server.dll`.
- An incoming packet is decoded, and its fields turn into calls to `Server`. An allocation or decoding error calls `Disconnect`.
- An outgoing packet is encoded into a `0x2800` buffer (`0x19000` on failure) and goes out through `CDPClientProxy::Send`.

Rules for network packets:

- Only the field codecs define the wire format. The VC6 container layout, the structure padding and the pointers do not reach the network. The port's containers are modern STL, with serialisation per element.
- Quirks of the original that are kept on purpose:
  - The length of the second block of the dialog (`FmtStr::flatten`) is declared, but the copy uses the length of the first.
  - When a deal is accepted, the identifier is written into the incoming buffer and not read from it.
  - The capacity of the character name differs: 24 characters in `RemoteClient`, 64 in `RemoteServer`. The port's packet has the 64 characters the client's sender fills; the decoder, which runs on the server, copies at most 24, as `RemoteClient` does (`SCreateCharacterInfo::Name`).
  - In the receive loop of `RemoteClient` the pointer advances only by the header.
- Buffer COMMON packets distinguish borrowing, transfer of ownership and copying. The length and the content go on the wire.

`SetRemoteClientResponseData` builds the host discovery response: an ASCII prefix with the PvP and new-player-admission flags, the version, the server ID and signature, and a UTF-16 description.

## FLServer.exe

FLServer.exe is an MFC application (dynamic MFC 14, multibyte, in the port) with one document-oriented window. The window shows a console (`CFLServerView`) or a summary form (`CFLSummaryForm`), switched by `SwitchView`. `InitInstance` loads `ServerResources.dll` (`src/Resources/serverresources`) as the resource handle. All menus and dialogs come from there.

- **Exports.** The original exports 71 names. Seventy are its own copies of members of classes from shared headers (`CAccount`, `PlayerDB`, `IServerImpl`, `CDPServer`, `CGunWrapper`, `CDeadReckonedVector`, …). They are byte-for-byte identical to the copies in the DLLs that own the classes. The 71st is `ServerLogf`. The port provides the same exports through `src/FLServer/FLServer.def`: 70 forwarders to the exports of the owner DLLs (ordinals as in the original) and one of its own.
- **Threads.**
  - The start-up thread runs `IServerImpl::Startup`. `PollStartupThread` collects the result.
  - The server thread loads `motd.dat` and runs the `Update` / `ElapseTime` loop under `GServerMutex`, with the run-permission handshake. It writes the frame time and `ServerStats` into the document.
  - The "gun" thread drives `CGunWrapper` (the registration with the list server) once a second. It runs only if publishing is enabled. See [gundll.md](gundll.md).
  - The shutdown thread runs `IServerImpl::Shutdown` while a modal wait dialog is shown.
  - `LockServer` and `UnlockServer` serialise the access of the UI thread to the Server.dll data.
- **Configuration.** The settings dialog stores `FLServer.cfg` in the user directory (binary, no padding): the version (3 is written), server name (UTF-16), description, password, "Allow New Players", "Internet Accessible", maximum players 1..128, and "Allow Players to Harm Other Players" (since version 3). The `/C` command-line switch accepts the saved settings without showing the dialog.
- **Log.** `ServerLogf(ErrorCode, fmt, …)` filters by level (low nibble) and category. It writes to `OutputDebugString`, the console, an optional file and, for levels 0 and 1, to `c:\fl-server-errors.log`. It is installed as the DACOM `FDUMP` hook for the lifetime of the console, and it is passed to `RemoteClient` through `SetServerLogFunction`.
- **Crash report.** An unhandled exception closes the DP session and starts `dw15.exe` with a shared block. The client filter in `freelancer.exe` does the same. The code exists twice, with no shared library.
- **Chat.** The chat windows (account, system, the whole universe) send `IServerImpl::SubmitChat` with a two-node rich-text list in `BinaryRDLWriter`. The receive hooks are installed at initialisation.
- **Code that the original builds but never calls** is not ported, or is carried over as a class only. This covers the "Server Settings" dialog (130), the second `motd.dat` loader and two `CFLServerApp` functions. `CCreateAccountDlg` and `CServerInfoDlg` exist as classes with no constructors in the call graph.
- **Header split.** `server_iserver.h` (`IServer`, `IChatServer`, chat hooks) and `server_iserverimpl.h` (the `IServerImpl` of Server.dll) are separate, so that MFC code does not pull in Freelancer's `CObject` and the DX8 headers. `server_pub.h` must not include `server_iserverimpl.h`, because rpclocal declares its own `IServerImpl`.

## The character save file (`FUN_06d4ccd0`)

`PlayerData::serialize_to_file` (`FUN_06d4ccd0` in the original, `.text:06d4ccd0..06d4ea4f`, `RET 0xc`: `FileName`, `Description`, `DescripStrId`; port `src/Server/server_playerdb.cpp`) writes the character file. The file format and the other files are described in [saves-and-initial-world.md](../ini/saves-and-initial-world.md).

- The file is `key = value` text (`fprintf` through `.rdata:s_%s_=_%s_06d6b578`). The magic is `"FLS1"` (`.rdata:06d6b30c`), followed by the XOR-encoded text.
- The function does not write when the cheat check fired.
- The position and orientation of the player's ship (`.text:06d4d635..06d4d6aa`) come from `IObjInspect` slot 0 in single player. Otherwise they come from `cobject()` (only for `(ObjectClass & 0x503) == 0x503`), then `__RTDynamicCast` to `CRemotePhysicsController` (`.text:06d4d672`). The port uses `dynamic_cast<CRemotePhysicsController*>` in `src/Server/server_playerdb.cpp` (line ~1546). When the cast fails, the locals are not written (the original zeroes them at `.text:06d4d427..06d4d43d`).
- `FUN_06d4ccd0` does not create the account directory. When `fopen` fails, it logs an FDUMP (`PlayerDB.cpp` `0xad4`) and returns `AL = 0` (`.text:06d4cf96..06d4cfb1`). Four calls of `COMMON.DLL::BuildDirectory` in `PlayerDB` create the directory (`.text:06d511b6`, `06d51944`, `06d524da`, `06d53ee0`). The port has no `_mkdir`.

## Known limits

- `IServer` has exactly 92 slots (`+0x000..+0x16c`). The 93rd slot, `PushToServer` (`+0x170`), belongs to each `IServerImpl` and not to the interface. Argument layouts (`XFireWeaponInfo`, `SSPObjUpdateInfo`, …) and signatures are in `server_pub.h`, `server_types.h` and `server_iserver.h`.
- Where a `pub::SpaceObj` or `pub::Player` function differs from the original on purpose, the difference is described in [deviations.md](../deviations.md). Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).
- All 162 packet types have their payload layout in `src/rpclocal/rpc_payload_ch*.cpp` (see [rpclocal.md](rpclocal.md)).
- For each type, the SERVER-channel network paths need a check of sender, codec and receiver. A class in the registry does not prove that the type matches the original.
- The game logic of `IServer` stays in `Server.dll`. Loading `RemoteServer.dll` or the local single-player transport does not replace it.
