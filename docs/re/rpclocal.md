# rpclocal: the `IServer` / `IClient` transport and `CDAPacket` packets

`rpclocal.dll` is the local RPC proxy between `freelancer.exe` (the client half) and `Server.dll` (the game logic) in single player. It also defines the packet model that the network DLLs `RemoteServer.dll` and `RemoteClient.dll` follow.

This page is meant for anyone who adds or edits a packet, a dispatcher or an `IClient` or `IServer` slot. For the overall picture of the modules and the connection sequence, see [server.md](server.md).

Where things are:

- The registry of all packet types: `src/Network/RPCLocal/PacketRegistry.cpp`.
- Payload layouts: `Payloads.h`, `PayloadChannel1.cpp`, `PayloadChannel2.cpp` and `PayloadChannel3.cpp`.
- The Encode and Decode slots: `CDAPacket`'s own in `Transport.cpp`, kept by every class (see [deviations.md](../deviations.md), "rpclocal: the packet classes have no field-by-field Encode and Decode").
- Containers: `Containers.{h,cpp}`.
- Slots: the headers and the comments in the code.

The quirks of the wire format of the original that the port keeps are in [packet_format_quirks.md](packet_format_quirks.md). The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).

## What it does

The `rpclocal.dll` of the original is a two-way proxy, not a thin wrapper around `Server.dll`.

- `freelancer.exe` gets an `IServer`. In almost every method, the `IServerImpl` of rpclocal serializes the call into a packet and puts it on the client-to-server queue (`PushToServer`, vtable `+0x170`). The exceptions go straight into `Server.dll`: `Startup`, `Shutdown`, `ElapseTime`, `Connect` and `DisConnect`.
- `Server.dll` gets an `IClient`, which is an object of rpclocal (`GetClientInterface`, 126 slots). Each slot puts a packet on the server-to-client queue. Slot 9 (`+0x24`) is `PushToClient`.
- `IServerImpl::Update` drains the server-to-client queue. `HandlePacket` calls a slot of the real `IClient` from the exe (and of `IChatClient` for channel 1 opcode 5).
- The second queue is drained through `RPCDispatchToServer` (`FUN_06d86a70` in the original). It calls slots of the real `IServer` from `Server.dll`.
- Some functions are stubs in the original itself: `GetServerID` (always 0), `GetServerSig` (empty string), `GetServerStats`, `OnConnect` and `SetActiveConnection` (do nothing), and `SwapConnections` (always `true`).
- `rpclocal.dll` exports `GetClientInterface`, `GetChatClientInterface` (the second base class of the same object, one slot), `GetServerInterface` and `GetChatServerInterface`.

## The `CDAPacket` packet

The packet base class is exactly `0x20` bytes (`CDAPacket`, `src/include/RPC/Packet.h`). The fields of the concrete type follow it.

| Offset | Contents |
|----------|-----------|
| `+0x00` | `vptr`, 4 slots: destructor, Encode (codec A), Decode (codec B), dump |
| `+0x04` | use counter (the constructor sets 1) |
| `+0x08` | reserved for the queue link |
| `+0x0C` | **`m_PacketID` = `Channel << 16 \| Opcode`**; the dispatchers read exactly this |
| `+0x20` | start of the type-specific payload |

The total object size differs per type (the argument of its `operator new`, from `0x24` to `0xEC`).

In single player, packets are not turned into bytes. The queue stores pointers (`CPacketQueue`, `CRPCConnection`), and no copies are made. Only the network transport needs the Encode and Decode slots. Destruction is slot 0 (`scalar deleting destructor`).

`Channel = m_PacketID >> 16` and `Opcode = m_PacketID & 0xFFF`. The dispatcher drops an unknown channel.

| Channel | Direction | Types | Opcode | Handled by |
|-------|-------------|------:|--------|---------------|
| 1 | both directions ("fast": physics/combat/trade/state buffers) | 21 | 1..0x1D | client: `HandlePacket`; server: `RPCDispatchToServer` |
| 2 | server -> client (major game events) | 81 | 1..0x5B | `HandlePacket` |
| 3 | client -> server (player requests) | 60 | 1..0x47 | `RPCDispatchToServer` |

There are 162 `FLPACKET_*` types in total. Three registrars register them: `RPCRegisterCommonPackets` (`FUN_06d9ace0`, channel 1), `RPCRegisterServerPackets` (`FUN_06d9bc80`, channel 2) and `RPCRegisterClientPackets` (`FUN_06d9f100`, channel 3). The registry is kept in `CPacketFactory` (`RegisterType(packetID, name, factory)`). It is created at `Startup` and shared by all instances in the DLL.

The table from opcode to `IClient` or `IServer` slot is not stored separately. It is the code of the dispatchers: `IServerImpl.cpp` (`HandlePacket`, server to client) and `PayloadChannel3.cpp` (`RPCDispatchToServer`). Each case there is the `deliver` column of the codec of the corresponding type.

## Delivery

- **Queues.** `CDAConnection` (`CRPCConnection`, `Transport.h`) holds pointer queues (`CPacketQueue`). `Connect` creates it and starts it in single-buffered mode (a server-bound and a client-bound queue). `PushToServer` without a connection drops the packet without a message.
- **Queued packets.** Every packet is queued by pointer, as in the original, `SET_WEAPON_GROUP` (0x11) included. The packet carries its payload in the layout of its type in the original (`RPCPayloadCodec` in `Payloads.h`: payload size, `marshal` and `deliver`). Packets that own their blocks free them in their destructor. These are the "buffer family" of channel 1, `POP_UP_DIALOG` and the lists. Where the original stores the caller's pointer in the payload, the port does the same.
- **Containers.** `Containers.cpp` serializes lists (equipment, collision groups, names, missions, and others). The packet owns the nodes, the records and the strings.
  - rpclocal links `Common.lib` (`src/Network/RPCLocal/rpclocal.vcxproj:55`) and works with the real Common types. The `rpclocal.dll` of the original imports 417 symbols from COMMON.DLL by name (`.rdata:06db3004`, `06db3070..06db308c`, `06db30d8`, `06db30ac`), among them `EquipDesc::is_internal`, `make_internal`, `set_hardpoint`, `set_*` and `StringAlloc`.
  - ch2 `SETEQUIPMENT`, `SETCARGO` and `REMOTEOBJECTCARGOUPDATE` use `EquipDescVector` (`RPCEquipHandleFromVector` and `RPCEquipVectorFromHandle`, `Containers.cpp`). Equipment is interned through the real `EquipDesc` and `StringAlloc`.
  - ch3 `REQEQUIPMENT` and `REQCARGO` use `EquipDescList`. `REQCOLLISIONGROUPS` uses `std::list<CollisionGroupDesc>`. `DAMAGEOBJECT` holds the Common `DamageList` (`Payloads.h`). `MISCOBJUPDATE` holds `std::wstring` and `std::vector<unsigned int>` (`IClient.h`: `SendServerMiscObjUpdateMotd`, `SendServerMiscObjUpdateFormation`).
  - The list nodes (0x0c, 0x10 and 0x14 bytes) and the 4-byte handle are wire layouts. They do not replace Common types; the collision-group node holds Common's `CollisionGroupDesc`. The 0x18 equipment record `RPCEquipWireRecord` is declared once for rpclocal and the remote DLLs, in `src/include/RPC/EquipWireRecord.h`.
- **Wire format.** The port reproduces every quirk of the packet format of the original, because both ends of a connection must agree on the bytes. The quirks are listed in [packet_format_quirks.md](packet_format_quirks.md).
- **Threading.** The run permissions (`GiveServerRunPermission` and `WaitForClientRunPermission`) are ordinary `Common.dll` imports. The order of the `Update` steps is described in [server.md](server.md).

## Gaps

- The payload layout of every packet type is in `PayloadChannel1.cpp`, `PayloadChannel2.cpp` and `PayloadChannel3.cpp` (the tables `g_CommonPacketCodecs`, `g_ServerPacketCodecs` and `g_ClientPacketCodecs`). The only channel 3 type that has no sender and no handler in the original itself is `GFREQUESTSHIPINFO` (0x0A).
- The original calls the unpackers `HandleCharacterInfo` and `HandleDamageObject` (channel 2, opcodes `0x03` and `0x05`) without going through `HandlePacket`.
- The numeric output of `CServerLaunchPacket::Dump` and `CServerCharSelectVerifiedPacket::Dump` (`PacketDump.cpp`) differs from MSVCP60 in the `float` and `double` format (see [crt_compat.md](../crt_compat.md)). Binary serialization is not affected.
