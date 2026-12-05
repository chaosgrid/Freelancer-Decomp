# Retail packet format: quirks to preserve

The port stays compatible with retail servers and clients. Both ends of a connection must agree on the bytes, so every asymmetry of the retail wire format is reproduced. Do not fix them. A fix on one side alone puts bytes on the wire, or reads bytes from it, that the other end does not expect. What a receiver does with a malformed packet is a separate matter. It can be made safer without changing the format.

This page lists the quirks that the port reproduces. It is not a list of deviations, because the port does exactly what retail does. The packet model is in [rpclocal.md](rpclocal.md). The end of the page explains how a source comment refers to a quirk.

Conventions:

- Addresses without a module name are in `rpclocal.dll` of the original.
- The port code is in `src/Network/RPCLocal/`. The codec comments (`Wire*.cpp`, `Containers.cpp`, `Transport.cpp`, `PayloadChannel*.cpp`) carry the addresses too.
- Channel 1 is `FLPACKET_COMMON_*` (both directions), channel 2 is `FLPACKET_SERVER_*` (server to client), and channel 3 is `FLPACKET_CLIENT_*` (client to server).
- "ch2 `0x29`" is the packet `0x20029`.

## 1. Rules that apply to every channel

### 1.1 Routing header without bounds checking

`FUN_06da1380` (`06da1380..06da13b2`) contains no `CMP`, `TEST` or conditional jumps. It always returns 0, and it sets the cursor to 2. The port uses `CRPCMarshalStream::PutHeaderUnchecked` (`Transport.h`, `Transport.cpp`) in all 48 encoders. With `Capacity < 2`, two bytes are written past the buffer and success is reported, as in retail. The `if (result) return 0x16` branches are never taken in retail either. The sticky error is cleared at the call site (74 sites, `06dae650..06dae65a` and others).

### 1.2 Delivery: always through the queue, some from file-level statics

There is no synchronous delivery. All types go through the queue, as in retail. Retail delivers some types from `.data` objects, so they are not reentrant there either. The port keeps file-level statics for them (see ch2 section 3.1 and ch3 `LOGIN` and `CREATENEWCHAR`).

### 1.3 Session id passed by reference

The unit replacing the session id is passed by reference for ch2 `0x30, 0x33, 0x3e, 0x3f, 0x40, 0x41, 0x43, 0x44, 0x46, 0x47, 0x4b, 0x4c` and by value for the rest; `IClient` slot 9 has the retail shape `(x, Packet)` (`src/include/RPC/IClient.h`, `LocalClientProxy.cpp`: `SendPacketClientRef` dereferences, like `06d8b238`).

### 1.4 Packet statistics

`.data:06dbbf4c`, `FUN_06da16b0`: the decoder adds `Length + 2` to the statistics, but compares the uncorrected length with `Max + 2` (`06da4eff..06da4f0b`, `06d9313b..06d93147`). A new maximum must therefore exceed the old one by 4. The average is an unsigned `DIV` (`06da4c80`, `06da4f13`). Port: `g_RPCPacketStats` (`Transport.cpp`).

### 1.5 The packet dump slot

Packet slot `+0x0c` (`Dump(std::ostream&)`): 12 of the 162 types have a body, the other 150 share an empty `RET 0x4`. Retail prints three wide strings (LOGIN, SELECTCHARACTER, CREATENEWCHAR) through `operator<<(void const*)` (`.rdata:06db318c`, ordinal 439). This prints an address and not the text. The port does the same (`PacketDump.cpp`).

### 1.6 Shapes shared by several packets

- **Blob decoders** of three different shapes are not unified: `LAB_06d978f0` / `LAB_06d97730` allocate unconditionally, `LAB_06da62d0` / `LAB_06da5bc0` reuse the buffer, `LAB_06db10e0` skips a zero counter. `LAB_06da5bc0` writes a NUL at `Buffer[Size]` into the reused buffer too (`06da5ca1`, a 1-byte overflow).
- **Equipment decoder** (`FUN_06da2480`) leaks on a short buffer (`LAB_06da26dd`), calls `operator new(HardpointSize)` with zero without a check (`06da265c`) and silently loses an element when `operator new(0x18)` fails (`06da2510`).
- **Hardpoint vector growth.** Vectors grow one element at a time by the retail policy `Size + max(Size,1)` (`RPCRetailVectorAppend`, `Containers.h`; `06da5682`, `06da5945..06da5a1f`).

### 1.7 Bytes retail never writes

Where retail leaves padding or the tail of a field uninitialised, the port writes zeros. This is a safety fix, described in [deviations.md](../deviations.md) ("All modules: indeterminate stack bytes are written as zeros"), which lists the places where such bytes reach the wire, and not a wire quirk. The wire size and the bytes that retail does write are the same.

## 2. Channel 1 (`FLPACKET_COMMON_*`, both directions)

### 2.1 `0x02 FIREWEAPON`

Bit `0x20` (tier 64.0 for Z) is never set (`06da514b FCOMP` without continuation), although the writer (`06da53c5`) and the reader (`06da5859`) handle it. Two "exactly one hardpoint" tests of different widths (`06da516d CMP EAX,1` → bit `0x40`, `06da5466 CMP AL,1` → whether to write the counter) diverge on 257 ids. The hardpoint vector grows by the policy of section 1.6.

### 2.2 `0x10 STOPTRADELANE`

`IClient+0x01c STOPTRADELANE` (`0x06d8bd10`, `RET 0x10`) writes one of its four arguments into the packet; the receiver (`06d839fe`) sees zeros in the other two. The reverse direction (`IServerImpl::StopTradelane`, `06d8e770`) writes three dwords — `MarshalServerBoundStopTradelane`.

### 2.3 `0x11 SET_WEAPON_GROUP` and the buffer family (`0x13`, `0x16`..`0x1a`, `0x1c`): IClient senders keep the caller's block, IServerImpl senders copy

**Retail, IClient direction.** `0x11 SET_WEAPON_GROUP` (`0x06d8b4f0`) puts a raw `(buffer, length)` pair into the packet without an ownership flag (`payload+0x08` is not written). The packet borrows the pointer of the caller. `0x13/0x17/0x19/0x1a/0x1c` (`0x06d8b540`, `0x06d8b7a0`, `0x06d8b7f0`, `0x06d8b890`, `0x06d8b840`) set the literal 1 in `payload+0x08` (`06d8b573`, `06d8b7d3`, `06d8b823`, `06d8b873`, `06d8b8c3`): this is the ownership flag, the class destructor (`06d9b1a0`, `06d9b4c0`, `06d9b580`, `06d9b640`, `06d9b700`) frees the caller's block, so Server.dll hands them `operator_new` blocks. `0x16`/`0x18` copy (`0x06d8b5b1`, `operator new(0)` yields a non-null block).

**Retail, IServerImpl direction.** Seven types (`0x06d8e000` 0x13, `06d8e080` 0x16, `06d8e100` 0x18, `06d8e1c0` 0x17, `06d8e240` 0x19, `06d8e2c0` 0x1c, `06d8e340` 0x1a) copy via `operator_new` + `REP MOVS` and set the flag; only `SET_WEAPON_GROUP` (`06d8dfb0`) borrows the pointer. The packet layouts differ too: `IServerImpl::PopUpDialog` (`06d8e180`) writes one dword at `packet+0x30`; `SPObjUpdate` (`06d8dc30`) reads a 0x30-byte `SSPObjUpdateInfo` with a `double` at `+0x20` (narrowed to float); `SubmitChat` (`06d8ecd0`) writes the target id at `+0x00`, the length at `+0x08`, a copy of the body from `+0x0c`.

**Port.** The flag is `ownsBuffer` (`src/Network/RPCLocal/Payloads.h`, `PayloadCommonBuffer`), the packet destructors free the block, and `RPCCopyIntoPacketBlock` (`PayloadChannel1.cpp`) copies; `0x11` is `MarshalBufferCommon(..., false, 0)` (the dangling-pointer window is reproduced); the server side is `MarshalServerBoundBufferCopy` (`IServerImpl.cpp`).

### 2.4 `0x12 PLAYER_TRADE`

- The `IsMPServer` test is inverted between the encoder (`06da70ad JNZ`) and the decoder (`06da74ac JZ`) — the bounds check and the reported length differ (`CRPCMarshalStream::Reserve`, `PutDwordUncounted`, `GetDwordUncounted`).
- The decoder's sub-type `0x40` branch returns code `0x16` instead of `0x17` (`06da7541/52`).
- A sub-type with several bits sends only the header and the sub-type byte (jump table `06da73b0` / `06da7818`).
- The packet factory writes `0xffffffff` at `packet+0x34` (`06d9bafa`): `src/Network/RPCLocal/PacketRegistry.cpp`, per-type classes. (Ch3 `0x22 DBGCREATESHIP` writes `0x3f800000` at `packet+0x4c`, `06da0e46`, see section 4.)
- Sub-type `0x80` does not transmit the session id (`StopTradeRequest` receives `payload+0x08`).
- Sub-type `0x10` leaves `Health = 1.0f` (no `set_status`, `06d83842` / `06d8baa0`).
- Sub-type `0x40` (accept trade) in the decoders of the two remote modules: after the accept byte, the decoder stores the packet's target (`packet+0x28`) into the received buffer at the cursor instead of reading it (`remoteserver.dll` `06c004ab`, `remoteclient.dll` `06b691bb`). The target keeps its constructor value 0, and four bytes of the received message are overwritten. The port's receivers pass that 0 on as the target of the accept in the client process (`src/Network/RemoteServer/ServerPacketReceivers.cpp`) and do not read the target in the server process (`src/Network/RemoteClient/FLServerPacketHandler.cpp`). Port: `CPlayerTradePacket::Decode` (`src/Network/RemoteCommon/CommonPacketCodecs.cpp`) makes the same store in the client process. On the server, where retail's store lands past the counted end of the message, the port only advances the cursor ([network_hardening.md](../network_hardening.md), PLAYER_TRADE on the server).

### 2.5 `0x1b POP_UP_DIALOG`

`LAB_06da5de0`: the length of the second block is written as `sizeB` (`06da5ede`), but `sizeA` bytes are copied from `bufferB` (`06da5ee8`, `06da5f14`/`06da5f19`, `06da5f29`); the decoder `LAB_06da5fe0` reads `sizeB` back. The stream desynchronises when the sizes differ. Port: `src/Network/RPCLocal/WireChannel1.cpp` (`CCommonPopUpDialogPacket::Encode`), the same bytes as retail.

## 3. Channel 2 (`FLPACKET_SERVER_*`, server to client)

### 3.1 Delivered from file-level statics: `0x02`, `0x06`, `0x0a`, `0x21`, `0x22`

ch2 `0x02 LOGINRESPONSE`, `0x06 DESTROYOBJECT`, `0x0a ACTIVATEOBJECT`, `0x21 SYSTEM_SWITCH_OUT`, `0x22 SYSTEM_SWITCH_IN` are delivered from `.data` (`0x06dbb904`, `0x06dbb824/28`, `0x06dbb8f4..fc`, `0x06dbb82c/30`, `0x06dbb91c`) — not reentrant in retail either; port: file-level statics in `PayloadChannel2.cpp` (`g_LoginResponseStatic`, `g_DestroyObjectStatic`, `g_ActivateObjectStatic`, `g_SystemSwitchOutStatic`, `g_SystemSwitchInStatic`). The ch3 statics are in section 4.

### 3.2 `0x04 CREATESHIP` and `0x42 CREATESOLAR`

- The literal-hardpoint length and the wide-name length go out as the low byte of a dword (`06da3d79`, `06d97f7f`) while the body goes with the full length (`06da3da1`, `06d97fbf`) — names of 128/256 bytes and more desynchronise the two sides.
- Bit `0x04` of the flags is built from `payload+0x9c != 0` (`06d97d96`) regardless of the sender's choice (`06d895ef`); `payload+0x6c..0x78` is serialized by nobody.
- After the slot call, the CREATESHIP/CREATESOLAR statics are cleared by `CEqObjCreateInfo::clear` (`src/include/Server/CreateInfo.h`) ↔ the inline code `06d82f60..06d8300d` (dummy list nodes and the vector block are kept).

### 3.3 `0x08 CHARSELECTVERIFIED`

`payload+0x04` is neither written nor read by anyone.

### 3.4 `0x28 CREATELOOT`: the swap of `record+0x2c` / `record+0x30`

**Retail.** The sender `0x06d8aae0` and the receiver `caseD_28` (`0x06d811c8`) convert a 0x48-byte record to the 0x46-byte wire form and back; 16 of the 18 transfers are mutually inverse, two are not: sender `06d8abe3` (`record+0x30` → `wire+0x38`) and `06d8abea` (`record+0x2c` → `wire+0x3c`), receiver `06d812c7` (`wire+0x38` → `record+0x2c`) and `06d812cd` (`wire+0x3c` → `record+0x30`) — the fields are swapped over the round trip. The list counter is truncated to a byte (`06d811e9 MOVZX ESI,AL`), the walk uses a byte index over the whole list (`06d81267..06d812ea`). The packet sends two extra vectors only in single player (`06d92b7f`, `06d92ff1`).
**Port.** `src/Network/RPCLocal/Payloads.h` (the "RETAIL TRANSPOSITION" comment) and `PayloadChannel2.cpp` repeat both the swap and the walk.

### 3.5 `0x29 SETREPUTATION`

- The relation counter comparison is signed (`06d91f6a CMP EAX,0xff / JLE`); the sender uses `IsMPServer` (`06d921d0`), the decoder `SinglePlayer` (`06d92504`).
- The name length is written as the low byte and read signed (`06d92037` / `06d9246b MOVSX`), a negative length goes to `operator new` as is (`06d92471`).
- `arg+0x0c` is not serialized; the wide name is allocated as `(len+1)*4` while `(len+1)*2` is copied (`FUN_06d92710`).

### 3.6 `0x2b SETGROUPFEELINGS`

`LAB_06d91890` / `LAB_06d91a40`: the encoder does not write the relation counter (`06d91960` only compares it), the decoder reads a counter word (`06d91b3b`). Reproduced in both directions (`WireChannel2.cpp`, `CServerSetGroupFeelingsPacket::Encode`); safe — an element is 8 bytes, the counter is bounded by the decoder's checks.

### 3.7 `0x2c CREATEMINE`, `0x2d CREATECOUNTER`, `0x37 CREATEGUIDED`

`CREATEGUIDED payload+0x00` and `CREATEMINE payload+0x44` do not travel (`06da8850`, `06da9aab`); the CREATEMINE tail `+0x10..0x1f, +0x2c..0x43` is inside `if (SinglePlayer())` on both sides (`06da9745` / `06da99fe`); these are different codecs (CREATEMINE translates the archetype through `LargeIDToSmallID`, `06da965a`).

### 3.8 `0x2e SETADDITEM`

Decoder (`WireChannel2.cpp`): `operator new` (`06d97398`) *before* the bounds check (`06d973a3..06d973b1`) — with a truncated packet the block stays allocated (the packet destructor frees it); the old hardpoint is not freed (unlike `0x4f`, `06dad539/44`) — a twice-decoded packet leaks.

### 3.9 `0x32 REQUESTSPACESCRIPT`

Decode (`LAB_06d98850`): copies `Name` into a packet pointer (`06d98911`, `06d9891f`) that nobody allocated (the ctor `FUN_06d9db10` zeroes it). The port repeats the copy without its own allocation (`WireChannel2.cpp`, the decoder, next to `CServerRequestSpaceScriptPacket::Encode`).

### 3.10 `0x4e SETDIRECTIVE`

Retail does not write six padding bytes (wire+0x09..0x0b, +0x91..0x93); the port does not write them either (null-source `PutBytes`), the size 0x94 is the same.

### 3.11 `0x4f SENDCOMM`

- `payload+0x54` is written (`06d890db`) and not read (`06d83083` pushes 0).
- `payload+0x50` is quantized in two steps — `FMUL float 0.1f` and `FMUL double 255.0` (`06dad26d`, `06dad278`), `PutQuantizedTwoStage` (`WireChannel2.cpp:682`), the decoder multiplies by `1/25.5` (`06dad614`) and zero-extends the byte. Do not fold into a single constant. The reason for the two steps is not known. The explanation by x87 53-bit precision and the statement in `src/Directory.Build.props` (24-bit precision after `CreateDevice`) contradict each other.

### 3.12 `0x54 MISCOBJUPDATE`

The string decoder takes `wcslen` of a copy with a terminator (`06d992d2`) — an embedded NUL truncates; the encoder sends all elements of `Ids` (`06d99023`), the decoder reads as many as the byte says (`06d9960d`); the string buffer is `malloc`/`free` without a test (`06d99271`).

## 4. Channel 3 (`FLPACKET_CLIENT_*`, client to server)

- **`0x01 LOGIN`**: delivered from `.data:0x06dbba38` (a static in `PayloadChannel3.cpp`); a real MSVCRT `_wcslwr` over the packet (`06dafc1d`, `WireChannel3.cpp:89`).
- **`0x05 REQUESTCHARINFO`** does not transmit the `bool` (the receiver pushes the literal 0).
- **`0x0a GFREQUESTSHIPINFO`** is registered, but retail has no sender.
- **`0x22 DBGCREATESHIP`**: ch3 `0x22` writes `0x3f800000` at `packet+0x4c` (`06da0e46`); `src/Network/RPCLocal/PacketRegistry.cpp`, per-type classes.
- **`0x27 TRADERESPONSE`** does not round-trip: the common encoder `LAB_06da9110` sends the address of `Buffer`, the decoder allocates `Size` bytes and overwrites the pointer with the second dword (`06d9a6d3..06d9a702`).
- **`0x31 REQUEST_EVENT` / `0x32 REQUEST_CANCEL`** narrow `int` and `unsigned long` to a byte.
- **`0x39 CREATENEWCHAR`**: delivered from `.data:0x06dbbb10` (a static in `PayloadChannel3.cpp`). `FUN_06da1580` with a zero length does not store the advanced buffer pointer (`06da1612` is skipped by the jump `06da1614`) — the port leaves `m_MarshalPtr` untouched (`Transport.cpp`, `GetWideString`; `WireChannel3.cpp:518`); `wcscpy` into the name without a clamp under the retail null test (`06daf621`, `WireChannel3.cpp:521-527`).

## How source comments refer to this page

A comment next to code that reproduces one of these quirks states what retail does at the address and that the port matches it. It points here for the reason (`docs/re/packet_format_quirks.md`). Add a newly found quirk of the same kind to the section of its channel and packet type.
