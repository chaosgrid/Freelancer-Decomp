# Deviations from retail

This file lists the places where the port knowingly does something other than the retail game. Comments in `src/` refer to the entries by their heading. Read it together with [substitutions.md](substitutions.md), which explains the term "substitution".

The entries come in five groups, in this order:

1. Features that exist only in the port.
2. Changes needed to run on current Windows.
3. Safety fixes. Retail reads memory it never wrote, reads or writes past the end of a buffer, uses memory it freed, or returns a value without meaning, so its behaviour is undefined. The port behaves in a defined way.
4. Places where the port gives the same behaviour from different source code.
5. Parts of the original that the port leaves out.

Every entry is permanent.

Not recorded here:

- Bugs of retail that the port reproduces on purpose. They are in [retail_bugs_kept.md](retail_bugs_kept.md).
- Quirks of the retail packet format that the port keeps so that it stays compatible with retail servers and clients. They are in [re/packet_format_quirks.md](re/packet_format_quirks.md).
- Differences that follow from the rule "no retail ABI": modern `std::` containers instead of VC6 nodes, different struct sizes, and export names and ordinals that differ from retail's where a type is declared differently. A module built for the retail program files therefore does not work with the port; see [dll_inventory.md](dll_inventory.md), "Plugins and mods built for the original".
- Small differences of source form without a behaviour of their own (the group "Same behaviour, different source" records the larger ones): port-only helper functions that hold code retail writes inline, an argument the callee never reads that is dropped, a result that retail leaves unrounded on the x87 stack and the port returns as `double` inside a module, and a container or ownership the port keeps in another shape.

An entry says what retail does (with the address in the retail program file), what the port does (with the file in `src/`), and why. Its `Status:` line gives the group.

Defects of retail that the port corrects are listed in [retail_bugs_fixed.md](retail_bugs_fixed.md). Most of those fixes change nothing with the stock game data. The few that do are named on that page. Examples: a fleeing trader far from its lane ring now runs towards the ring, a stale list highlight is cleared, and the nav map shows every member of a group of three or more. Fixes that change how the stock game looks or plays are optional there: they are off unless a define is set.

## Port-only features

### Client: widescreen resolutions, Hor+ cameras (WIDESCREEN)

Status: permanent. Port-only feature, with no build switch.
Module: freelancer.exe / Client.

Retail only knows 4:3:

- The settings page holds five fixed 4:3 resolutions, each at 16 and 32 bit (`Create`, `FUN_004a9790`, `0x004a982f..0x004a98bc`). The selection is identified by width and colour depth.
- It accepts a device mode only when `Width * 3 == Height * 4` (`FUN_004af120`).
- Cameras store a horizontal half-angle and derive the vertical one from the viewport aspect (`FUN_0040fd60`, `FUN_0040f8c0`, `FUN_00556ce0`, `FUN_0041a140`).

On a wide screen the picture therefore loses its top and bottom, and the Win3D interface (camera `DAT_0067dbf8`) is cropped.

The port does this:

- Hor+ cameras. The stored horizontal half-angle means the angle at 4:3 of the same height. A camera whose viewport covers the whole surface width widens the tangent by `surface aspect / (4/3)` (`src/freelancer/Client/Core/widescreen.h`). The inverse conversions divide by the same factor. HUD window viewports (target, comm, nav map, preview) are not wider than the surface and stay on the retail maths. The letterbox keeps the full width and cuts only the height. At an aspect wider than 1.85 the bars do not go negative.
- The interface stays 4:3 in the centre, scaled by height. Code that tied its scale to the surface width takes `WidescreenEquivalentSurfaceWidth` instead. This covers font selection (`FUN_00416110`, `FUN_00416f50` and their cache key), the HUD bands (`FUN_004d5410`), contact captions, the steering circle, lead markers, the ticker, the nav map and the cursor. The loading picture is drawn 4:3 in the centre.
- The mode list of the settings page is built from the device modes, in this order: every resolution of at least 800×600 whose aspect ratio is within 1 % of the desktop's (for example 1366×768 on a 1920×1080 desktop), ascending, including resolutions above the desktop size; then those of the original's five resolutions (800×600, 1024×768, 1152×864, 1280×960, 1600×1200) that the device reports and that are not already listed; then the resolution the game is running in, if it is not already listed. Other aspect ratios are not listed, except the resolution the game is running in. A desktop narrower than 4:3 adds no resolutions of its own. The list holds up to 32 resolutions; the smallest of the desktop's shape are dropped first. On a device with more than 16 MB of video memory each resolution is listed once, at 32 bit, and a 16-bit entry is listed only for the mode the game is running in; on a smaller device the list is at 16 bit, as in the original. The page identifies the selection by width, height and colour depth. The Defaults button selects the original's default mode (1024×768 at 32 bit with hardware transform and lighting, else 800×600); when that mode is not listed it selects the first listed 800×600 entry, where the original selects its first slider position, which is 800×600. The device-mode lookup (`FUN_004af120`) accepts every aspect ratio. Without a saved `[Display] size`, a fullscreen start on a desktop of at least 800×600 and at least as wide as 4:3, on a device with more than 16 MB of video memory, uses the desktop resolution; otherwise it uses 1024×768 or 800×600, as the original does. In a window, resolutions whose window, client area plus frame, does not fit the work area of the desktop are not listed, except the resolution the game is running in.
- Corner HUD windows sit at the screen edges (like HudShift). `HUD_Status` goes to the right. `HUD_Target`, `HUD_ContactList` and the comm window `HUD_Receiver` go to the left. The NeuroNet buttons `NN_MainButton` go to the right. In the main menu the buttons go to the left, `Version` to the right and the logo to the left edge.
- The world positions of those windows do not change. While a window is drawn, updated or receives the mouse (Win3D bypasses in `win3d.cpp`), the Win3D camera `DAT_0067dbf8` is shifted (`src/freelancer/Client/Space/HUD/hud_widescreen.cpp`). Meshes, Project/Unproject and mouse rays therefore agree at any depth. Centred children (`SpecialModeText*`, `ScaledBackground`) are not shifted.

Known limits:

- Full-screen 2D elements other than the loading picture are stretched.
- Drawing inside corner windows that counts pixels from the surface width without a camera is not shifted.
- The LOD threshold in `RendComp` (viewport width / XScale) picks a slightly coarser LOD on a wide screen than on 4:3 of the same height.

### Client: single-instance guard can be switched off in freelancer.ini

Status: permanent. Port-only key `allow_multiple_instances` of the port-only section `[Developer]`, whose default is the retail behaviour. The other keys of that section are described in [developer_switches.md](developer_switches.md).
Module: freelancer.exe (`src/freelancer/Client/Core/main.cpp`, `WinMain` and `ClientAllowsMultipleInstances`, retail `FUN_005b2f50`).

**Retail.** `WinMain` starts with `CreateMutexA(NULL, FALSE, "FreelancerClient")` (.text:005b2f87..005b2fac). A null handle, or `GetLastError() == ERROR_ALREADY_EXISTS` (0xb7), jumps to the exit (LAB_005b3385) and returns 1. Only one client runs per machine.
**Port.** The mutex is created at the same place, unconditionally. When it already exists (or the handle is null), the port does not exit there. It builds the folder path of the program and changes the current directory to it, which is what retail does next as well, and then decides. The decision uses the port-only key `allow_multiple_instances` in `[Developer]` of `Freelancer.ini` in that folder (`bin/freelancer.ini` carries it commented out). If the key is missing or false, the client closes the mutex handle and leaves `WinMain` with 1. If it is true, the client carries on. A refused second client does nothing between the mutex and the exit except the change of directory and the read of the key.
**Why.** To test multiplayer by running several local clients against one FLServer. The key is read after the change of directory because the ini file is named relative to the program's folder.

### Common, RemoteClient: the server's log says which client filled the string pool

Status: permanent. Port-only log line and export, with no build switch.
Module: Common.dll (`src/Common/Text/common_stringcache.cpp`, `StringAlloc` and the export `StringCacheSetSource`), RemoteClient.dll (`src/RemoteClient/RemoteClient_transport.cpp`, `CRemoteClientProxy::OnReceive`).

**Retail.** `StringAlloc` (Common `06333ca0`) copies every new name into one static pool of 0x180000 bytes. When the pool is full it writes "StringCache overflow! (1536 KB)" to the log on every failing call (`06333dc5` for interned names, `06333d02` for temporary ones) and returns the shared empty string. The line does not say where the names came from.
**Port.** Common counts, per source, the strings copied into the pool and their bytes. Source 0 is everything not attributed to a client: the game's own data, the whole of single player and the client process. Sources 1 to 128 are the connection ids of RemoteClient.dll, which sets the source with `StringCacheSetSource` while it decodes and handles one client's message and sets it back to 0 afterwards (a scope object in `OnReceive`; the source is per thread, so FLServer's window thread is never counted against a client). The original's line is written as before. The first time the pool is found full in a process, one more line follows through the same log function and level: `StringCache full: game data <bytes> bytes in <n> strings, clients <bytes> bytes in <n> strings; most from client <id>: <bytes> bytes in <n> strings`, with up to two further clients in descending order of bytes. `StringAlloc`'s results, the pool and its cursors are unchanged; the tally is touched only when a string is copied into the pool.
**Why.** A client can fill a server's pool with invented hardpoint names (see [network_hardening.md](network_hardening.md)); the port keeps the original's handling and names the client in the log.

## Needed on current Windows

### SoundManager / SoundStreamer: Fraunhofer ACM (decode only) (SOUND-ACM-DECODE-ONLY)

Status: permanent. Needed on current Windows, whose system Fraunhofer codec reports the name `(decode only)`.

When retail lists the ACM drivers, it accepts only the exact name `Fraunhofer IIS MPEG Layer-3 Codec (advanced)` (`SoundManager.dll` `LAB_06ee8c60`, `SoundStreamer.dll` `LAB_06ef3f10`). The port also accepts the exact name `... (decode only)` in both modules (`src/SoundManager/SoundManager.cpp:442`, `src/SoundStreamer/SoundStreamer.cpp:96`).

The reason: the system Fraunhofer ACM in modern Windows reports the name `(decode only)`. The retail lookup rejects such a driver although it decodes the game's MP3/WAV. The first matching driver is selected. Opening and decoding still go through ACM. Other MP3 codecs are not accepted.

### `atoi`/`atol`/`_wtoi`: own copy of MSVCRT instead of the port's CRT

Status: permanent. Needed with the current C runtime, whose `atoi`/`atol`/`_wtoi` saturate where the retail ones wrap.
Code: `src/include/msvcrt_compat.h` (`MsvcrtAtoi`, `MsvcrtWtoi`).

Retail calls `atoi`/`atol`/`_wtoi` from the system `MSVCRT.DLL`. They loop without an overflow check, so the sum wraps modulo 2^32. The port is built with UCRT, where these functions saturate the result to `INT_MAX`/`INT_MIN`. The game data stores hash IDs as decimal numbers with the high bit set. For example, `ship_archetype = 2806013121` would turn into `0x7fffffff`. Every retail call is therefore ported as `MsvcrtAtoi`/`MsvcrtWtoi`. Their behaviour was compared with the 32-bit `msvcrt.dll` of Windows 10 19045: 2 million random strings, 0 mismatches.

Remaining differences:

- Retail asks whichever `msvcrt.dll` is installed in the OS. For old OS versions, the set of whitespace characters and Unicode digits accepted by `_wtoi` was not measured.
- The port takes `isspace`/`isdigit` from a fixed "C" locale table. Retail does not change `LC_CTYPE`, so in practice there is no difference.

Rule for new code: a port of a call to `MSVCRT.DLL::atoi`/`atol`/`_wtoi`/`_wtol` is written as `MsvcrtAtoi`/`MsvcrtWtoi`. If retail calls something else at that place (`strtoul`, its own parser), exactly that must be carried over. `src/Content` and `src/imeui` contain no bare `atoi`/`atol`/`_wtoi`. `src/RP9` has not been checked for this.

### FLServer: IRichEditOle reference across OnDestroy

Status: permanent. Needed with the current MFC and rich edit control, whose base `OnDestroy` drops the last reference to `IRichEditOle`.
Module: FLServer (`src/FLServer/FLServerView.cpp`, `CFLServerView::OnDestroy`, lines ~113-124).

**Retail.** `CFLServerView::OnDestroy` (.text:0040e170) calls `CRichEditView::OnDestroy` first. Then it calls `m_pDocument->GetInPlaceActiveItem(this)` through vtbl+0xb8. MFC's base OnDestroy calls `m_lpRichEditOle->Release()` and leaves the pointer set. With the MFC42 and riched20 of 2003, the control still held its own reference. The following query therefore hit a live object and returned NULL.
**Port.** Same calls in the same order, plus one extra `AddRef` on `m_lpRichEditOle` taken around them and released after the query. Under MFC 14 with msftedit, the base `Release` drops the last reference. Then `GetInPlaceActiveItem` → `IRichEditOle::GetObject` jumps through a freed vtable. This crashed when the server window was closed (crash dump `FLServer.dmp`, EIP 0x78 under `CFLServerView::OnDestroy+0x68`).
**Why.** Retail's call order is kept with the modern control. Dropping or reordering the query after the destroy would change what retail does.

### DALib: IPv6 host enumeration answers dropped

Status: permanent. Needed with the current DirectPlay, which also answers over IPv6. IPv6 hosts are not supported.
Module: DALib (`src/DALib/CDPClient.cpp`, `DPN_MSGID_ENUM_HOSTS_RESPONSE` case of the message handler `CDPClient::HandleClientMsg`).

**Retail.** `EnumerateHosts` (.text:065c2870) builds a TCP/IP host address with no hostname and calls `IDirectPlay8Client::EnumHosts`. The handler queues every `ENUM_HOSTS_RESPONSE`. DirectPlay 8.1 was IPv4-only, so every sender was IPv4. The client stores the sender's `hostname` and parses it with `inet_addr` (`CLoginMgr`, 005acea9..005acf78). `CRemoteServerImpl::Connect` rebuilds `x-directplay:/hostname=<host>;port=<n>`.
**Port.** The handler reads the sender's `hostname` and does not queue an answer whose host contains `:` (`wcschr(SenderHost, L':')`). The current dpnet.dll enumerates over IPv4 and IPv6. A link-local `fe80::…` sender (no scope id) breaks `inet_addr` and Connect. The IPv4 answer of the same host arrives on the next retry.
**Why.** An explicit IPv4 broadcast hostname on the enumeration address did not stop the IPv6 answers. The port drops them in its own handler, which does not depend on the system.

### movie.dll: the onexit table initializer returns 0

Status: permanent. Needed with the current C runtime, which treats a nonzero result of a `.CRT$XI` initializer as a failure.
Module: movie.dll (`src/movie/MovieRuntime.cpp`, `MovieInitOnexitTable`).

**Retail.** The initializer `LAB_06acf888` allocates the onexit table and returns with the table pointer still in EAX (`06acf8ac..06acf8b6`). The VC6 runtime that retail links calls these initializers without testing their result.
**Port.** The function returns 0. Under the current C runtime a nonzero result of an initializer in `.CRT$XI` makes the start-up of the module fail.
**Why.** The result has no meaning in retail, so the port can give the value the current runtime expects. Nothing else reads it.

## Safety fixes

The fixed value of the unwritten chat gate variable is a safety fix too. It is described in the entry "Server.dll: chat commands on std::wregex instead of GRETA".

### Universe loader: stack slots start at zero, `CopyRelPath` is bounded

Status: permanent safety fix. Retail reads two stack slots it never wrote and overruns a stack buffer with a long file name. The port zeroes the slots and bounds the copy.

The loader `FUN_06337250` (`SYSTEM`) keeps two stack slots between INI sections that retail does not zero: the `[System]` position (`+0x74`) and the `[Object]` nickname. Their first values in retail are stack garbage. In the port they are 0 (`src/Common/Universe/common_universe.cpp:83`).

`CopyRelPath` (`:329`, = `0633753a` and `063367e8`) copies the system file name byte by byte into a `0x108` stack buffer, without a bound. The port stops at the bound. For names shorter than the buffer the result is identical.

### FUN_00402500 aliasing: base `Inherit` of ICliObj does not free the chain

Status: permanent safety fix. Retail reads freed memory when the destination and the source of the chain copy are the same. The port does not free the chain in that case.
Code: freelancer.exe / SPACE_OBJ (`src/freelancer/Client/Common/client_cliobj.cpp`).

The base `Inherit` `LAB_00406970` (`FCliObj::Inherit`, `client_cliobj.cpp:2110`) first copies fields member by member (the donor's `+0x04` lands in the recipient). Then it calls `FUN_00402500(&this->LodHead, Src->LodHead)` (`0x00402500..0x00402575`). If this gives `*Dest == Source`, retail frees the donor's shared LOD chain (`0x00402510..0x00402520`) and then reads the freed nodes (`0x00402550`, `0x00402565`). This is a use-after-free, and its outcome depends on the MSVCRT heap. Either way the recipient is left with an empty chain (`*Dest` = null, the copies are lost) and the donor with a dangling pointer.

The port (`CopyLodChain`, `client_cliobj.cpp:1474`) does not free the chain in the only differing case, `*Dest == Source != null`. The recipient gets the same result (empty), and the donor keeps a live chain. The port builds no copies of the nodes at all, while retail builds them and loses them. Every caller still sees the same empty list, and nothing leaks.

On every other path (`*Dest != Source`) the port frees the destination's chain and leaves the slot null. This is also retail's result: its copies are unreachable and leaked.

With regular data this case does not occur. `LAB_00406970` sits in slot 7 only for CliRoot and CliEQShield. `inherit =` in `DATA\` occurs only for `[Light]`. CliEQLight has its own `FUN_0040b0a0`, which does not call `FUN_00402500`.

### DALib `CDPClient::ConnectToServer`: the two address objects are released after a failed connect call

Status: permanent safety fix. Retail leaks two DirectPlay address objects per failed connect call. The port releases them.
Code: DALib.dll (`src/DALib/CDPClient.cpp`).

`ConnectToServer` (`065c2610`) creates a host and a device `IDirectPlay8Address` and calls `IDirectPlay8Client::Connect`. When the call returns neither `S_OK` nor `DPNSUCCESS_PENDING`, retail returns false at `065c2764` without releasing either address. Only the success path releases them (`065c276f..065c2780`).

The port releases both addresses after the call on every path, as retail does after a successful start. After a failed call no operation is in flight, so DirectPlay holds no reference to the addresses. The leak is two small COM objects per failed attempt, so there is no observable difference.

### `Gun::get_hp_type_by_index`: an index equal to the count returns `HpTypeNone`

Status: permanent safety fix. Retail accepts an index equal to the element count and reads one dword past the vector. The port returns `HpTypeNone`.

`Gun::get_hp_type_by_index` (`062f68c0..062f690a`) compares the index with the size of the `HpGunTypes` vector (members `HpGunTypesBegin`/`HpGunTypesEnd`) with `CMP EDX,EAX / JG` (`062f68f8`). It therefore accepts `Index == Count` and reads a dword past the end of the array.

The port (`src/Common/Archetypes/common_archetype_weapons.cpp:357`) returns `HpTypeNone` for this index, as for any other out-of-range one. With an empty vector, the default table `DAT_063ecc38` is used (24 dwords, `0 <= Index <= 0x17`). Those bounds match.

The same applies to `ShieldGenerator::get_hp_type_by_index` (`src/Common/Archetypes/common_archetype_equipment.cpp:1464`; the non-empty-vector branch stops at `Count`).

The names of the `HpAttachmentType` enumerators are not from retail, because an enum leaves no symbols in the binary. Only the values are from retail. The names come from the `hp_gun_type` strings of the archetype loader.

### All modules: indeterminate stack bytes are written as zeros

Status: permanent safety fix. Retail passes on or keeps bytes it never wrote (stack and heap garbage). The port writes zeros, or another fixed start value where the entry names one.

**Retail.** Local structures on the stack or heap do not write some of their bytes (padding, upper halves of words, field tails). The "value" then goes to the wire or to the receiver as garbage. For example, `HandlePacket` has a frame without initialisation (`SUB ESP,0x214` at `06d81185`), and the packet constructors do not touch the payload. In the same way, constructors leave members as the allocator returned them, and functions use locals or out-parameters that no path has written. For example, the `MPCritSec` constructor (Common.dll `06304750`) writes only the byte `+0x18`, and the `CERepairDroid` constructor (`0629fbc0`) writes only its vtable.
**Port.** It writes 0 (or the start value named in the list). Retail's value is undefined, so it cannot be reproduced.
**Why a player cannot see it.** Most of the values below are written by retail before anything reads them; there the zero is never seen. The places where a reader can see the value are marked "read". There retail goes on with whatever the memory held, and the zero is one of the values that memory can hold, so the port behaves as retail can.

Known places in rpclocal:

- ch2 `CREATEMINE +0x0e` (`Info.Pad0e`, `rpc_payload_ch2.cpp`; retail writes the word `+0x0c`, `06d81ae7`).
- `REPAIROBJECT +0x06` (`Info.Pad_0x06`, `06d82b73/63/5f`).
- `CHARSELECTVERIFIED +0x04`.
- `SETDIRECTIVE` padding `+0x09..0x0b` and `+0x91..0x93` (heap packet, `06d9d030`).
- `REQUESTSPACESCRIPT`: the tail of the 0x104 field after the name copy, and the byte `+0x14` for a foreign enum (`06d8aa84..06d8aaa1`).
- ch3 `LOGIN`: the 0x404 window (`wcscpy` into a stack window, `rpc_payload_ch3.cpp`).
- `DAMAGEOBJECT`: the upper half of the record id (`06d9081d`, `DamageEntry::SubObjId` is a `ushort`).
- `CollisionGroupDesc::Id`, upper half on decoding (`rpc_wire_varlen.cpp`). The nodes are built from eight uninitialised stack bytes: `FUN_06d85500` from the slot `ESP+0x14`, and only the word `06d8f6af` is written.
- The upper halves of the `CollisionGroupDesc` and damage list nodes (`06da47d5`, `06da490b`).
- `RPCIDBlockFromWire` (`rpc_containers.cpp`): the eight costume ids, which retail leaves as heap contents.
- `DeliverCreateGuided` (`rpc_payload_ch2.cpp`): `+0x26` and `+0x36` of the stack record.
- `CServerSetMissionObjectivesPacket::Decode` (`rpc_wire_ch2.cpp`): bytes 0..3 of each objective record, which retail leaves as heap contents.
- `MarshalCharacterInfo` (`rpc_payload_ch2.cpp`): before the first record retail's copy pointer is unwritten. The port treats it as null, which `FUN_06d955c0` skips.

Known places in Server.dll:

- `EQInfo` in `pub::SpaceObj::Dock` and `SetDockEquipment` (`src/Server/Space/server_pubspace.cpp`, `src/Content/SpaceSupport/DockQueues.cpp`). Retail writes the dword `+0` and the byte `+4`.
- `PhySys::CreateParms` in `JumpIn`, `Relocate` and `Launch` (`Name[1..7]`, `Pad27`; `SpaceObj_InitTransferParms`).
- `FInvincibility` in `SetInvincible` and the `SPRequestInvincibility` record (padding `+6/+7`, `server_iservers.cpp`).
- `payload+4` in `IServerImpl::CommComplete` when both ids fail to resolve.
- `PhantomParms +0x07..0x0f` in `Phantom::Create`.
- `SrvLauncher::SrvLauncher` (`src/Server/Space/server_serverequip.cpp`): `+0x0c` and `+0x10`.
- `SrvMineDropper::launch` (same file): `+0x4c` / `+0x50` of the launch record (used only for guided munitions).
- `Ship::Ship` (`src/Server/Space/server_ship.cpp`): `+0xB4`.
- `Ship::request_event` (same file): bytes `+0xd..+0xf` of the message for request type 0.
- `pub::AI::SubmitState` (`src/Server/server_pubai.cpp`): the fields of the zone record that the zone kind does not use (`+0x08`, `+0x14`, `+0x54` for a box, `+0x08` for kind 2, `+0x00` for an unknown kind, `+0x04` for an unknown mode).
- `Server_NotifyRepChange` (`src/Server/server_pubrep.cpp`): `+0x04` in single player, `+0x08` / `+0x0c` in multiplayer (rpclocal serializes them).
- `PlayerData::serialize_to_file` (`src/Server/server_playerdb.cpp`, `FUN_06d4ccd0`): the orientation copied into the character record. Only the `rotate` branch writes it; when that branch does not run (the character is docked, or its ship is not found), retail copies nine stack dwords into the record, and the port copies zeros. On a missing reputation vibe, `Vibe::Get` writes none of its out-parameters. Retail then hands an unwritten stack word to `WideToHex` as the name pointer and uses unwritten affiliation, rank and relation count. The port starts the name pointer at null, on which `WideToHex` faults, and the other three at `0xffffffff`, 0 and 0, which are therefore never used.
- `PlayerDB::create_restart_file` (same file): the dword the template's magic is read into starts at 0, so a file shorter than four bytes matches neither magic.
- `Server_LoadInitialDlls` (`src/Server/server_dlls.cpp`): a line whose priority matches no row keeps the previous priority; for the first line that is stack contents in retail and 0 (`HIGHEST`) in the port. Read in that case.
- `MakeInvincibleAction::Trigger` (`src/Server/server_fuse.cpp`): bytes `+0x0a` / `+0x0b` of the record.
- `IServerImpl::CharacterSelect` (`src/Server/server_iserverimpl.cpp`): `+0x04` of the `SETREPUTATION` argument.
- `SubmitDirective` (`src/Server/server_pubai.cpp`): the padding `+0x09` and `+0x91` (rpclocal zeroes it again).
- `Guided::update` (`src/Server/Space/server_guided.cpp`): the aim point when the second look-up finds no target (an earlier test rules this out).
- `Guided::on_collision`, `Bullet::on_collision` (same file): `+0x10..+0x1b` (the hit position) of the munition collision record.
- `IServerImpl::SystemSwitchOutComplete` (`src/Server/Space/server_iservers.cpp`): `+0x1f..+0x25` and `+0x27` of the transit creation parameters.
- `IServerImpl::PlayerLaunch` (same file): the hardpoint position, read when the call that fills it fails, and the rank before the call.
- `FObserverTrackedList::FObserverTrackedList` (`src/Server/Space/server_observer.cpp`): the allocator byte.
- `Observer::update` (same file): the two 2-byte pads of the `CREATEGUIDED` record.
- `StarSystem::StarSystem` (`src/Server/Space/server_starsys.cpp`): the allocator bytes of the ten object lists and `+0x04`.
- `StarSystem::add_player` (same file): `+0x0c` of the `SETREPUTATION` record.
- `StarSystem::load_object` (same file): the fields of the creation parameters that retail's inlined constructor leaves and `CSolar::ReadObj` overwrites.
- `CCharacterSet` (`src/include/server_characterset.h`): `SaveFailureCount`, which `CharacterInfoReq` does not write when its flag is set.
- `CEqObjCreateInfo`, `CShipCreateInfo` (`src/include/server_createinfo.h`): the accessory array `+0x24..+0x43`, the position and quaternion `+0x4c..+0x64`, and the two vectors of the ship info. Every fill overwrites them.
- `FSavedCharacter` (`src/include/server_playerdata.h`, `FUN_06d46ab0`): position, orientation, interface and the accessory slots past the count.

Known places in Content.dll (files under `src/Content/`), besides the `EQInfo` of `SetDockEquipment` above:

- `ChooseDockTerminal` (`SpaceSupport/DockQueues.cpp`): the difference vector before the first `GetHardpoint` call.
- `FContentShipBase` (`NPCs/ShipBase.h`, `NPCs/ShipBase.cpp`): `CurrentDirective` (`+0x164`) starts at `end()`; every user stores `end()` before reading it.
- `ActLockDock::ActLockDock` (`Missions/MissionAct.cpp`): `+0x74`.
- `ActSendComm::ActSendComm`, `ActEtherComm::ActEtherComm` (same file): the accessory slots of the costume.
- `ActSpawnShipRel::ActSpawnShipRel` (same file): `+0xd8`.
- `FMissionLoot::FMissionLoot` (`Missions/MissionObject.cpp`, `FUN_06f18c10`): `+0x62` / `+0x63` of the loot record.
- `FContentBase::GetCommoditiesForSale`, `FContentBase::GetCommoditiesInDemand` (`Bases/BaseDB.cpp`): the count and the minimum inventory when a market call fails. Read in that case.
- `LoadGcsExclusions` (`Bases/GenericScripts.cpp`): the voice id before the first `voice` line. Read for an empty first voice.
- `HasCombatVoiceRoles` (`Comms/Gcs.cpp`): the type when `GetType` fails. Read in that case.
- `FGcsConversationManager::Update` (`Comms/Gcs.cpp`), received in `FNpcShipEventList::HandleMessage` (`SpaceSupport/NpcShipEvents.cpp`): the fifth word of the message the conversation manager sends itself.
- `FEncounterParameters` (`Encounters/EncounterParams.h`): `+0x04..+0x14` and `+0x28` of the zone key local, which `FUN_06f78ef0` overwrites before use.
- `FRandEncParams::FRandEncParams` (`Encounters/RandomEncounters.cpp`, `.h`): `+0x0c`, `+0x10` (null) and `+0x88`.
- `FRandEncTLParams::Spawn` (same files): the location when `GetLocation` fails. Read in that case.
- `FCargoScanRoute::FCargoScanRoute` (`Guides/PatrolGuides.cpp`): `+0x58` starts at 0, and `+0x5c` of the copy at -1.0 ("off").
- `ActSetOrient::ActSetOrient` (`+0x40..+0x4c`), `ActNnPath::ActNnPath` (`+0x0c`, `+0x50` / `+0x54`), `ActPlayerForm::ActPlayerForm` (`+0x40`, null), `ActSetVibeLblToShip::ActSetVibeLblToShip` and `ActSetVibeShipToLbl::ActSetVibeShipToLbl` (`+0x44` / `+0x48`) (`Missions/MissionAct.cpp`). `ActLockDock` and `ActSpawnShipRel` (listed above) start their member at -1, a value `Execute` treats as no choice.
- `CndDistCircle::Matches` (`Missions/MissionCnd.cpp`): `+0x78` when `GetLocation` fails. Read in that case.
- `FMissionObject::PlaceJumpersAtLaunch` (`Missions/MissionObject.cpp`, `FUN_06f14c10`): without a player state, the selection kind starts at 0 and the orientation at identity. Read in that case.
- `FMissionRandEncRespawn` (`Priority`) and `FMissionObject` (destination system and exit gate) (`Missions/MissionObject.h`).
- The members of the objective list directives that the factory does not write (`Missions/MissionObjList.h`); `Parse` writes them before any reader.
- `FMissionObject::SnapshotVibeInfos` (`Missions/MissionSave.cpp`): the reputations of the label rows.
- `GetFactionFeelingMask`, `GetVibeFeelingMask` (`NPCs/Cargo.cpp`): the mask after a failed look-up. Read in that case.
- `LoadFactionProps` (`NPCs/FactionProps.cpp`): the frame locals that outlive a section.
- `FContentNpcShip::Relocate` (`NPCs/NpcShip.cpp`): the position and orientation locals when none is given. Read in that case.
- `CollectHostileGroups` (`RandomMissions/DestroyMission.cpp`): the feeling when `GetReputation` fails. Read in that case.
- `FRandomMissionData` (`RandomMissions/RandomMission.h`): `random_seed` (`+0x64`). Read: a save without the key keeps the start value.
- `FDestroyMission` (`+0x25c`), `FRmOffer` (`+0x2c..+0x38`), `FRmShipComponent` (`+0x44`), `FRmSolarComponent` (`+0x34`), `FRmObjectiveType2` (`+0x48..+0x5b`), `FRmObjectiveType3` (`+0x6c`, null), `FRmObjectiveType4` (`+0x5c`) (`RandomMissions/`).
- `LoadSolarFormations` (`RandomMissions/RandomMissionDB.cpp`): the two values that a line reuses from the previous `pos` line. Read for the first line.
- `LoadKillableSolars`, `LoadVignetteCriticalLoot` (`RandomMissions/RandomMissionLoot.cpp`): the value compared with the previous section's before the first successful call (read), and `WhyDesired` / `ArchetypeId` of the temporary record.
- `FRmParamText::Parse` (`RandomMissions/RandomMissionRuntime.cpp`): the value that an unknown name appends, for the first value. Read in that case.
- `InitEmptyRing`, `BuildNnPath` (`SpaceSupport/SpacePaths.cpp`): the position of the empty rings, the entry point, and the position and reputation of the start ring.
- `SetFormationAttitudes` (same file): the type when `GetType` fails. Read in that case.

Known places in Common.dll (files under `src/Common/`):

- `GotoBehavior::GotoBehavior` (`AI/Behaviors/common_gotobehavior.cpp`): the tail of the proximity watcher (`ProxCruiseSpeedRatio`, `ProxZoneFlags`, `SavedFlags388`). Read: `Update` can read `ProxZoneFlags` (`062fe1c4`) before `FUN_062c2af0` writes it.
- `DrasticEvadeBehavior::DrasticEvadeBehavior` (`AI/Behaviors/common_drasticevadebehavior.cpp`): `+0x2c` (retail `FUN_062c8730` writes the base part and `+0x30..+0x40` only; `OnEngage` writes `+0x2c` before `OnUpdate` reads it).
- `InstantTradeLaneBehavior::InstantTradeLaneBehavior` (`AI/Behaviors/common_itlbehavior.cpp`): every own field; retail `FUN_062cee50` installs the two vtables and writes nothing else.
- `LargeShipBehavior::Update` (`AI/Behaviors/common_largeshipbehavior.cpp`): the parts of the `FAiTarget` scratch that are not used.
- `MatchThrottle2Idea::MatchThrottle2Idea` (`AI/Ideas/common_matchthrottleidea.cpp`): `+0x28`, `+0x4c` and `+0x50`, which retail `FUN_062d5aa0` leaves to `SetWatchAnd...` and `SetContext`.
- `BreakAwayIdea::BreakAwayIdea`, `DodgeMissileIdea::DodgeMissileIdea`, `SplineMoveIdea::SplineMoveIdea` (`AI/Ideas/`): the fields their retail constructors do not write.
- `FaceIdea::FaceIdea` (`AI/Ideas/common_faceidea.cpp`): among others the region `+0x65..+0x8b`, which retail `FUN_062d6750` does not write. Read: case 2 of `FaceIdea::Update` reads three floats of it (`+0x6c`, `+0x78`, `+0x84`) as an up vector, so retail rolls the ship towards a direction that depends on the heap contents, and the port computes with a zero vector.
- `DirectiveWaitForShip::DirectiveWaitForShip` (`AI/common_directiveops.cpp`): `+0x10`; retail `062db250` writes `+0x04..+0x0c` only. Nothing in Common.dll reads the member.
- `RayTransformedBoxNearestHit`, `RaySegmentCapsuleFirstHit` (`AI/common_airaycast.cpp`): the two-point scratch. Read: retail copies from it also when the clipper found no hit (a zero or NaN ray direction, no valid parameter); the port then hands out the zero point.
- `SystemManagerTimerTable::FindClosestObstacleToAvoid` (`AI/common_sysmgr_timertable.cpp`): the six box values. Read when `get_archetype_extents` fails.
- `SystemManager::SystemManager` (`AI/common_systemmanager.cpp`): `OwnerObjectId`, `Pad15`, the thrust manager after its owner, `TractorOwner`, the owner and check timer of the repair manager, and the cached parts of `SelfTarget`.
- `Archetype::Root::Root(Root const&)` (`Archetypes/common_archetype.cpp`): `Companion` starts at null; retail's `operator=` releases a companion pointer it never set.
- `Archetype::EqObj::EqObj(EqObj const&)` (`Archetypes/common_archetype_ships.cpp`): `bNomad` and `bDockingCamera` get the values of the default constructor.
- The `inherit =` copy in the `[Ship]`, `[Solar]` and `[Asteroid]` loaders (`Archetypes/common_archetypeloader.cpp`): the base `operator=` runs straight from the donor. Retail runs it from a temporary whose `+0x04` is never written and which `Root::operator=` then releases.
- `NewChar::Database::Load` (`Archetypes/common_newchar.cpp`): the name, description and money of the first `[Package]` start at 0.
- `ScriptBehavior::unmarshal`, `MissionVendorProperties::unmarshal` (`Bases/common_scriptbehavior.cpp`, `Bases/common_baseproperties.cpp`): the stack cell of the last dword (`+0x25c`) and of `IconTextureId` starts at 0. It differs only for a truncated buffer.
- `CHARACTER_ID::CHARACTER_ID` (`Core/common_id.cpp`): the whole buffer; retail writes only `Buffer[0]`.
- `MarshalBuffer::get_Costume` (`Core/common_marshalbuffer.cpp`): the local costume and the scratch of a short read.
- `MPCritSec::MPCritSec` (`Core/common_mpcritsec.cpp`): the bytes of the critical section.
- `CNonPhysAttachment::CNonPhysAttachment` (`Equipment/common_cattachment.cpp`): `CachedShieldFlag` (`+0xd`).
- `CEEngine::CEEngine` (`Equipment/common_ceengine.cpp`): `+0x48`.
- `ComputeAimAngles` of `CEGun` (`Equipment/common_cegun.cpp`): the lead vector. Read when `ComputeTgtLeadPosition` fails (a destroyed gun).
- `CELauncher::CELauncher` (`Equipment/common_celauncher.cpp`): the barrel records apart from `EngineIndex`.
- `CELauncher::ComputeLaunchInfo` (same file): the orientation and padding of the default record.
- `CERepairDroid::CERepairDroid` (`Equipment/common_cesmallequip.cpp`): `HitPts`.
- `CArchGroupManager::CArchGroupManager` (`Objects/common_carchgroup.cpp`): `+0x04` / `+0x05`.
- `CAsteroidField::CAsteroidField` (`Objects/common_casteroidfield.cpp`): `SystemId` (`+0x40`).
- `CAsteroid::CAsteroid` (`Objects/common_casteroidobj.cpp`): `bMine`, `bInstantKill`, `OpaqueE4`.
- `CAsteroidCube::CAsteroidCube` (`Objects/common_casteroidsystem.cpp`): `CubeId`, `Orient`, `Pos`, `SystemId` and the byte `+0x44`.
- `CAsteroidSystem::CAsteroidSystem` (same file): `FindIter` starts at `end()`.
- `CShip::CShip` (`Objects/common_cship.cpp`): `+0x21c`.
- `LaneAction::LaneAction` (`Objects/common_laneaction.cpp`): `+0xcc..+0xe7` and `+0xf9..+0xfb`.
- `FLControllerGolem` (`Physics/common_controllergolem.cpp`): the pad at `+0x10` of the motion block.
- `PhySys::AttachGolemController` (same file): `+0x1c` of the parameters keeps 0.0f; retail copies an unwritten stack local there. Nothing reads it.
- `CDeadReckonedVector::CDeadReckonedVector` (`Physics/common_deadreckonedvector.cpp`): `Samples` and `Timestamps`.
- `PhySys::Controller::Controller` (`Physics/common_phycontroller.cpp`): `+0x0c`.
- `CostumeDescriptions::load_costumes` (`Reputation/common_costume.cpp`): the scratch record.
- `Reputation::set` (`Reputation/common_reputation.cpp`): the id fields (`+0x14`, `+0x18`, `+0x1c`) of a group the function creates; retail copies stack contents into them.
- `Behavior::Behavior` (`AI/common_behavior.cpp`, `FUN_062d2020`): `BehaviorMgr` and bits 2..7 of `StateFlags`.
- `IBehaviorManager::IBehaviorManager` (`AI/common_behaviormanager.cpp`): the fields its constructor does not write, among them a byte into which retail ORs bit 0.
- `BaseIdea` (`AI/Ideas/common_idea.h`): `Context` (`+0x0c`).
- `FaceIdea::Update` (`AI/Ideas/common_faceidea.cpp`): a local that no writer leaves outside 0..5.
- `DirectiveFaceOp::DirectiveFaceOp` (`AI/common_directiveops.cpp`, `062dafb0`): the orientation. `SetZoneBehaviorParams::SetZoneBehaviorParams` (same file, `062dad60`): the mode and the box.
- `Personality::JobStruct::JobStruct` (`AI/common_personality.cpp`, `src/include/common_personality.h`): the rest of the two attack order arrays, `bWaitForLeaderTarget` and `ScanForCargo`.
- `FleeBehavior::FleeBehavior` (`+0x3c..+0x48`), `FollowBehavior::FollowBehavior` (`Distance2a8`), `FormationBehavior::FormationBehavior` (`FaceAxis2ac`, `FUN_062cbfe0`), `StrafeBehavior::StrafeBehavior` (`FUN_062c9540`) (`AI/Behaviors/`).
- `SystemManagerTimerTable::BuildAiTargetList` (`AI/common_aitargetlist.cpp`): the fields of the target record besides the six it writes.
- `PotionHelper` (`src/include/common_repairmanager.h`): `Type`, which only slot 0 writes.
- `CharacterProperties::CharacterProperties`, `CostumeHint::CostumeHint` (`06311370`): the accessory ids of the costume; `BaseHint::BaseHint` (`063111e0`): `Kind` (`Bases/common_baseproperties.cpp`).
- `SetpointProperties` (`src/include/common_roomdata.h`): the padding byte `+0x02`.
- `CPlayerAccount::GetTextKey` (`Core/common_playeraccount.cpp`): the 0x2c-byte stack buffer.
- `CEquipTraverser::CEquipTraverser` (`Equipment/common_cequip.cpp`): `Current` (`+0xc`).
- `CSimple::CSimple(CSimple const&)` (`Objects/common_csimple.cpp`, `FUN_062811b0`): retail copies bit 0 into the flag byte with XOR / AND / XOR and keeps the other bits of a byte it never wrote. The port stores bit 0 alone.
- `CSolar::init_physics` (`Objects/common_csolar.cpp`): the bytes of the defaults.
- `InitEquipStatusBits` (`Objects/common_iobjinspectimpl.cpp`): the bits that retail's inlined copies in `HasReadyWeaponSlot` and `SetWatcherActive` leave.
- `PhyArch::LoadSurfaces` (`Physics/common_phyarch.cpp`): the values before their first read; a later read keeps the previous part's value, as in retail.
- `PhySys_FillTemplateInertia`, `PhySys_FillTemplateDamping`, `PhySys::BuildIVP_Sphere` (`Physics/common_physys_build.cpp`): the template floats at `+0x30` and `+0x48`, which retail fills from an unwritten stack slot, and the unread bytes of the defaults.
- `CRemotePhysicsController::do_simulation_controller`, `PhySys::RCBegin` (`Physics/common_remotephysics.cpp`): the fourth dword of a copied point. Nothing reads it.
- `BspPartition::SplitEntries` (`Physics/common_spatial.cpp`): the best plane before a candidate wins.
- `XMLReader::read_buffer` (`Text/common_rdlio.cpp`): the reserved words of the `VARIANT`.
- `TRANode::TRANode`, both constructors (`Text/common_rdlnodes.cpp`, `src/include/common_text.h`): `+0x08`, which nothing reads.
- `RenderDisplayList::RenderDisplayList` (`Text/common_renderdisplaylist.cpp`): the allocator byte `+0x00`.
- `TextRenderContext::TextRenderContext`, both constructors (`+0x20`, `+0x28`), and `DeviceTRC::DeviceTRC` (`ClipRect`) (`Text/common_textrender.cpp`).
- `NebulaExclusionZoneMgr::NebulaExclusionZoneMgr` (`Universe/common_exclusionzone.cpp`, `062bc660`): `MaxDist` (`+0x14`). Nothing in Common.dll reads it.

Known places in the physics library of Common.dll (files under `src/IVP/`):

- `IVP_Ledge_Mindist::RescheduleCollisionEvent` (`ivp_collision/ivp_mindist.cpp`): `+0x28..+0x30` of the context.
- `IVP_Mindist_Base::IVP_Mindist_Base` (same file): the bits of `StateFlags` that retail keeps from the heap, the synapse fields, `+0x50..+0x58` and `+0x60..+0x6f`.
- `IVP_Ledge_Mindist::IVP_Ledge_Mindist` (same file): `ManagerNext` / `ManagerPrev`.
- `IVP_Contact_Point::IVP_Contact_Point` (`ivp_physics/ivp_contact_point.cpp`): the whole 0x74-byte object before the fields are set.
- `IVP_Simulation_Unit::IVP_Simulation_Unit` (`ivp_physics/ivp_simulation_unit.cpp`): the upper bits of `State`, and `Prev` / `Next`.
- `IVP_Real_Object::init_core_rest_state_and_damping` (`ivp_physics/ivp_real_object.cpp`): the inertia scratch for an object that is neither a polygon nor a ball. Retail breaks at `INT3` (`06345c78`) and then computes the inertia from stack contents; the port breaks at the same place and computes from zeros. Only polygons and balls exist in the game.
- `FIVP_ContactPointDeletedEvent` (`ivp_collision/ivp_listmanager_topology.cpp`): the fields of the event record that retail does not write (`06355261..06355284`).
- `IVP_SurfaceBuilder_Ledge_Soup::SplitBuildNodeList`, `IVP_SurfaceBuilder_Ledge_Soup::ComputeMassProperties` (`ivp_compact_builder/ivp_surface_builder_ledge_soup.cpp`): the fourth dword of a copied point, which no reader uses; and `Field_0x0C` of the accumulator (`ivp_surface_builder_ledge_soup.h`).

Known places in further modules:

- alchemy.dll: the beam ribbon (`FUN_06205720`, `src/alchemy/alchemy_appearances.cpp`): three ring indices and the previous position. `FRampSingle` (`src/alchemy/alchemy_ramp.h`): the cached span, segment and interpolator until `AddKey` / `SetMode` write them.
- EngBase.dll: `CopyTransformState` (`src/EngBase/EngBaseEngine.cpp`): the two locals of the centred radius pair.
- FLServer.exe: `CFLSummaryForm::CFLSummaryForm` (`src/FLServer/FLSummaryForm.cpp`, `0040e930`): `bInitialized`, which the timer and `OnUpdate` read.
- ReadFile.dll: `SeekFile` (`src/ReadFile/ReadFile.cpp`): the high dword of the size for a seek from the end. Read when `GetFileSize` fails.
- RendComp.dll: `AcquireMathEngine` (`src/RendComp/RendComp.cpp`, `FUN_06c34e60`): the out slot; `FLodSet::Resize` (`src/RendComp/RenderManager.cpp`, `FUN_06c31f30`): the switch floats; `FRenderManager::FRenderManager` (same file): the engine pointer; the sphere mesh's `Draw` (`src/RendComp/SphereMeshPlugin.cpp`): `+0x18` of the material context.
- RP9.dll: `FMgsdbDatabase::FMgsdbDatabase` (`src/RP9/Mgsdb.cpp`): the scanner fields, counters and copied structures; `FDirectX9::GetTextureFormat`, `FDirectX9::GetTextureDim` (same file): the surface descriptor, read when the call fails or the handle tag is neither 0 nor 1.

Known places in RemoteServer.dll (`src/RemoteServer/RemoteServer_serverchannel.cpp`, `RPCHandleServerPacket`): the padding and byte `+0x47` of each element of `CREATELOOT`; `+0x0c`, the padding and the rest of the display name of `SETREPUTATION`; the relation pointer of an empty `SETGROUPFEELINGS` list and its padding; `Pad0e` of `CREATEMINE`; bytes `+5..+7` of `SETMISSIONOBJECTIVESTATE`; `+0x1c` and the padding of `REPLACEMISSIONOBJECTIVE`; the entry pointer of `SETMISSIONOBJECTIVES` with a count of 0 (null); the word `+0x06` of `REPAIROBJECT`.

Known places in Thorn.dll (`src/Thorn/`):

- `CaptureLiveLightProps` (`ThornEvent.cpp`): the 0x24-dword output for a light entity and for other entity types, and the output of `FThornEvent::TickLightPropAnim` for a scene entity. The receivers read only the colour words.
- `FThornEvent::FThornEvent` (`ThornEvent.cpp`): the four reverb target words, which retail `FUN_06f49070` leaves unwritten on a type mismatch.
- `LoadPointsInternal` of the spline path (`SplinePath.cpp`): for a path of one point, retail grows the point vector with an unwritten stack fill that the start point reads as its second point; the port's storage is zeros. The case of 0 points is listed in [retail_bugs_fixed.md](retail_bugs_fixed.md).

Known places in SoundManager.dll: `FSoundManager::StartupDevice` (`src/SoundManager/SoundManager.cpp`). Retail copies the default algorithm name into its buffer only after it obtained a profile parser, so without a parser it compares an unwritten buffer. The port fills the buffer before it asks for the parser.

Known places in freelancer.exe (files under `src/freelancer/Client/`):

- `LoadRichFontsFromIni` (`Common/Fonts/rich_fonts.cpp`): the style id before the first `name` line.
- `FTexShape::SetRect` (`Common/Graphics/texture_shapes.cpp`): the frame block, so a failed call reads 0.
- `FShapeDB::FindOrCreate` (same file): the new value is a default `FTexShape`.
- `FShapeDB::Load` (same file): the group local starts at -1.
- `MiscUtilAppendRepInstanceName` (`Common/misc_util.cpp`): the display name pointer starts at null; on a miss of `GetName` the rebuild branch runs.
- `FCliShip::FCliShip` (`Common/client_cliobj.cpp`): `+0x54`, which only `Inherit` copies.
- `RichTextEditWin::Draw` (`Interface/rich_text_win.cpp`): the vertical offset for an alignment mode above 3.
- `FUiPageDesc::LoadFromFile` (`Interface/UIPage/ui_page_desc.cpp`): the float after the caption of a `UITextMsgButton` line starts at 0 before the first line. As in retail, a later line without the value keeps the previous line's; for the first line retail has stack contents.
- `PlayUiSoundSlotFlag1` (`Interface/ui_sounds.cpp`) and `NnVoicePlay` (`NeuroNet/nn_messaging.cpp`): the upper bits of the play key. Read: every such sound.
- `ChatTextInputDisplay::ChatTextInputDisplay` (`NeuroNet/Chat/chat_text_input.cpp`): the channel table pointer and the three flags (`+0x530..+0x539`). `Create` sets the table only when the global channel table exists, and `NextTarget` / `PrevTarget` read it without a null test in both versions, so without that table retail would use whatever the allocation held where the port uses null.
- `NnPrompt::NnPrompt` (`NeuroNet/Dialogs/nn_prompt.cpp`): `+0x330`.
- `NnInventory::SetProperty` (`NeuroNet/Economy/nn_inventory.cpp`): the toggle state before slot 42 writes it.
- `NnShipTrader::Create` (`NeuroNet/Economy/nn_ship_trader.cpp`): the format buffer, whose load retail does not test.
- `NeuroNetStoryStar::NeuroNetStoryStar` (`NeuroNet/Missions/nn_story_star.cpp`) and `NeuroNetMissionMessage::NeuroNetMissionMessage` (`NeuroNet/Missions/nn_mission_message.cpp`): the control pointers that `SetProperty` compares the clicked control against.
- `NnPreferences::SetSliderOption`, `NnPreferences::ShowRowTip`, `NnPreferences::RefreshRows` (`NeuroNet/nn_preferences.cpp`): the text is blanked and the info id is 0 outside the known values.
- `FGfScriptSequence::FGfScriptSequence` (`GameFlow/Thorn/gf_script_sequence.cpp`): `+0x68`.
- `FEquipVisualSet::Attach` (`Space/Effects/equip_visual_set.cpp`): dwords 1..3 and 16..22 of the joint payload.
- `DrawFlashlightFlares` (`Space/Effects/flash_light.cpp`): the frame block of the shine texture.
- `FAsteroidBillboardBlock::ComputeLighting` (`Space/Environment/asteroid_billboard.cpp`): the direction and colour before the first accepted light. Read when the first light is off.
- `FCommVoice::FCommVoice`, `FCommWindow::FCommWindow` (`Space/HUD/hud_comm.cpp`): the voice iterator at `+0x34`, padding bytes, and `+0x14..+0x23` of the window. Nothing reads them before they are written.
- `HudTarget::HudTarget` (`Space/HUD/hud_target.cpp`): `+0x58c` / `+0x590`.
- `HudTargetableObjects::HudTargetableObjects` (`Space/HUD/hud_targetable_objects.cpp`): `+0x3e8` / `+0x3ec`.
- `IClientImpl::SendServerCreateSolar` (`Space/client_iclient_space.cpp`): `+0x74..+0x90` and `+0xb8..+0xe7` of the creation parameters; `CShip::init` reads neither.
- `ClientObjDb_UpdateRemotePhysics` (`Space/client_objdb.cpp`): `+0x28` and the three bytes after `+0x2c` of `SSPObjUpdateInfo`. Read: sent to the server.
- `FClientShipGameobj::AttachPilotMesh` (`Space/client_ship_gameobj.cpp`): the hardpoint record, which retail reads whether or not the lookup filled it.
- `RequestBestPathRetail` (`Space/player_spawn.cpp`): bytes `+0x09..+0x0b` of the request. Read: sent to the server.
- `FCliTradeLane::FCliTradeLane` (`Common/client_cliobj.cpp`, `FUN_0040bd90`): the five effect pointers at `+0xb4`.
- `CursorConstruct` (`Common/mouse.cpp`, `FUN_0041e550`): `Fps` (`+0x68`).
- `FontStringChild::Paint`, `NumberStringChild::Paint` (`Common/Fonts/font_string.cpp`): the four rectangle dwords of the frame; the records carry their own coordinates.
- `FObjectShip::StartEngineSound` (`GameFlow/gf_object_ship.cpp`): bits 3..7 of the flag byte. Read: part of the sound's play key.
- `FGfScript::FGfScript` (`+0x34`, `+0x5c`, `+0x60`) and `FGfScript::SpawnCompound` (the category when a reference prop is missing; read then) (`GameFlow/Thorn/`).
- `FToolTipHoverInfo` (`Interface/tooltip_hover.h`), `ToolTipHoverInit` (`Interface/cargo_bar_control.cpp`), `WinControl::ShowToolTip` (`Interface/wincontrol_base.cpp`), `FUiFastTableTip` (`Interface/UIPage/ui_fast_table.h`), `HudTargetBase::UpdateSubTargetToolTip` (`Space/HUD/hud_target_base.cpp`): `+0x48..+0x5f` (world position and half extents) of the hover record.
- `FLImeInputBox::DrawString` (`Interface/fl_ime_input_box.cpp`): the tail of the origin record, which `Paint` does not read.
- `UiListBox::UiListBox` (`+0x8b0` / `+0x8b4`) and `UiShipViewControl::UiShipViewControl` (`+0x570..+0x578`) (`Interface/UIPage/`).
- `FLoginHistory::Load` (`Network/login_mgr.cpp`): the id before the first record. Read: a first record without a readable `id`.
- The constructors of `NnLoadSave`, `NnPause`, `NnPlayerInfo`, `NnPreferences`, `NnOfferDialog`, `NnRolloverControl`, `NnButtonControl`, `NnToggleButtonControl`, `ChatControl`, `NnDealer`, `FInventoryShipModel`, `NnInventory`, `MissionObjectiveWindow`, `MissionLogMoveToNNWindow` (`NeuroNet/`) and `HUD_Waypoint` (`Space/HUD/hud_waypoint.cpp`): members that their `Create`, `Init` or `SetMode` write before anything reads them.
- `NnDealer::Update` (`NeuroNet/Economy/nn_dealer.cpp`): the message id on the ship dealer's path unless a cap sets it. Read in that case (no message).
- `FClientShipGameobj::SubmitDraw` (`Space/client_ship_gameobj.cpp`): a local when the interface query fails. Read in that case.
- `JumpEffectIniLoad` (`Space/Effects/jump_effect.cpp`): the fields of the first section that the section does not set. Read in that case.
- `FCliMedAsteroidGameobj::ReportCollisionToServer` (`Space/Environment/cli_asteroid_med.cpp`): the word `+0x0a`. Read: sent to the server.
- `FCommMessage::FCommMessage`, `FCommChannel::FCommChannel`, `HUD_Receiver::HUD_Receiver` (`Space/HUD/hud_comm.cpp`): the members that retail leaves until the ini or `HUD_Receiver` sets them.
- `HUD_Core::DrawBars` (`Space/HUD/hud_core.cpp`): the saved z function when `GetRenderState` fails. Read in that case.
- `HUD_Maneuvers::RequestManeuver` (`Space/HUD/hud_maneuvers.cpp`): the type word when `get_type` fails. Read in that case.
- `HudTargetableObjects::DrawContactMarkers` and the lead-fire marker of `HudTargetableObjects::DrawOnScreenTarget` (`Space/HUD/hud_targetable_objects.cpp`): the projected vector. Read when the projection fails.

Known places in gundll.dll (files under `src/gundll/`):

- `CGunConnection::ScheduleHostDataFlush` (`GunHost.cpp`): the third word of the flush item, which retail leaves unwritten (`0x10005a40`; `0x10005a53..0x10005a75` write the other four). The queue does not read it.
- `GunXmlParse` (`GunXmlParser.cpp`): the pointer to the copied text, which retail takes from an unwritten stack slot and frees when the document cannot be allocated and the caller keeps its text (`0x1001cb91`, `0x1001cc78`). The library always hands its text over, so the path is not taken.
- `CGunQueue` (`GunNetQueue.cpp`): the allocator member, which retail leaves as the memory held when the creation of the queue's event fails.

**Scope.** The value does not exist in retail. New places that follow the same rule refer to this entry. The packet bytes that retail does write are unchanged (see [re/packet_format_quirks.md](re/packet_format_quirks.md)).

### Common.dll `ParseGUID`: the unread copy of the string tail is omitted

Status: permanent safety fix. Retail copies the rest of the string into a stack buffer it never reads, and overruns the frame on a long tail. The port omits the copy.
Code: `src/Common/Core/common_misc.cpp` (`ParseGUID`).

**Retail.** `ParseGUID` (`0631b9c3..0631bb64`): at `0631b9e7` a `strcpy` of the remainder of the string goes into a stack buffer (`[S+0x1c]`) that nothing reads. The other locals are Data1 `[S+0x18]`, Data2 `[S+0x14]`, Data4 `[S+0xc..0x13]` and the pair buffer `[S+8]`.
**Port.** The copy is omitted. Its only observable effect in retail is the frame overflow on a long tail. The null-GUID return and the parse itself match retail (see [re/common.md](re/common.md)).

### Common.dll error log hook: bounded `_vsnprintf` instead of unbounded `vsprintf`

Status: permanent safety fix. Retail formats each log message with an unbounded `vsprintf` into a 0x400-byte buffer. The port formats with a bound and truncates.
Code: `src/Common/Core/common_errorhandler.cpp` (`FdumpHook`).

**Retail.** `LAB_0630abd0` (`0630abd0..0630ad2b`) is installed as `FDUMP` by `ErrorHandler::activate` (`FUN_0630ad30`, `0630ad5f`). It handles every active log node that passes the log id and severity tests. For each one it calls `vsprintf` (`CALL [0x063991f4]` at `0630ac52`) into the 0x400-byte buffer at frame `+0x200` of its 0x600-byte frame, with no length limit. A message longer than 0x3ff bytes overruns the frame.
**Port.** `FdumpHook` formats into a `char[0x400]` with `_vsnprintf` and terminates the string, so a longer message is truncated. The output for a message that fits is identical.

### Key list loader: the group name index is bounded

Status: permanent safety fix. Retail stores into the group name array with an index it never checks. The port skips the store when the index is outside the array.
Code: `src/freelancer/Client/NeuroNet/nn_preferences.cpp` (`NnPreferences::LoadKeyList`).

**Retail.** `FUN_004af230` reads a `name` line of a `[Group]` block of the key list file and stores it into `GroupNameIds[Group]` (three dwords at `+0x82c` of the options page object). `Group` is reset to -1 at each `[Group]` header and is only set by `group_num`. Nothing tests it against the array. A `name` line before `group_num` therefore writes the dword at `+0x828`, just before the array. A group number above 2 writes past the end of the array, into the neighbouring members of the page object. The stock key list names its groups in the expected order, so this does not happen with unmodified data.
**Port.** The value is read as before. It is stored only when `0 <= Group < 3`. Otherwise the line is ignored and the loader goes on. The rest of the loader (the rows, the caption row of group 1) is unchanged.

### All modules: unbounded copies, formats and stores stop at the buffer

Status: permanent safety fix. Retail copies, formats or stores without a bound and overruns its buffer for long input or many entries. The port stops at the buffer.

**Retail.** A string is copied up to its terminator, formatted with `sprintf`, `vsprintf` or `"%s"`, or entries are stored with an index that nothing tests against the size of the array. For example, `File::set_name` (Common.dll `06262d90`) copies the name byte by byte into the 0x80-byte member until it meets the terminator. Input longer than the buffer, or more entries than the array holds, overwrites the memory after it.
**Port.** The copy, format or store stops at the end of the buffer: a longer text is cut, further entries are ignored. Where a list below says so, the port's buffer is larger than retail's instead.
**Why a player cannot see it.** For input that fits, the result is identical. Input that does not fit corrupts memory in retail, so there is no defined result to reproduce. The universe loader, the error log hook and the key list loader above are single entries of the same kind; `DebugPrint`, `FStory::OnLoad` and three mission script parsers are in [retail_bugs_fixed.md](retail_bugs_fixed.md).

Known places in Common.dll (files under `src/Common/`):

- `pub::StateGraph::LoadFromFile` (`AI/common_pubstategraph.cpp`): retail scans the name straight into its field and the type into a 0x100-byte stack buffer with an unbounded `"%s"`. The port bounds both and cuts the name to the field; names up to 0x3f characters are identical.
- `CopyZ` in `PetalInterfaceDatabase::load_from_ini` (`Archetypes/common_petaldb.cpp`): the value copies into the 0x400-byte buffers, and at most 16 extra values. Retail writes a 17th and later extra value through pointers that were never set.
- `LogEntryConfigure` (`Core/common_errorhandler.cpp`): the log name into 0x80 bytes.
- `log_comment` (same file, `FUN_0630b540`): retail formats into 0x100 bytes with `vsprintf`. The port formats into 0x400 bytes and cuts there; lines shorter than 0x100 bytes are identical.
- `CFLIDMaker::CreateStaticID`, `MakeLocationID`, `MakeId` (`Core/common_id.cpp`): the 0x100-, 0x100- and 0x80-byte stack buffers.
- `CEquip::IdentifyEquipment` (`Equipment/common_cequip.cpp`): the `sprintf` into 0x40 bytes.
- `File::open`, `File::set_name` (`Ini/common_file.cpp`): the name into 0x80 bytes.
- `INI_Reader::FBiniFile::JoinParams` (`Ini/common_ini.cpp`, buffer in `src/include/common_ini.h`): the buffer that joins the parameters of a binary ini value with ", " holds 0x1000 characters (retail 0x100) and is filled with bounded appends. Retail overruns into `bBini` and past the object when a joined value reaches 0x100 characters. The larger buffer moves `bBini` from `+0x1564` to `+0x2464`; every module that uses the reader is built from the same header.
- `CEqObj::init` (`Objects/common_ceqobj.cpp`): at most eight accessory ids. Retail stores the count unclamped and copies without a bound, so a count above 8 writes over the following members.
- `CostumeDescriptions::load_costumes` (`Reputation/common_costume.cpp`): at most eight accessories. In retail a ninth line overwrites the count.
- `XMLReader::read_file` (`Text/common_rdlio.cpp`): a converted file name of 999 characters gets a terminator; retail leaves it unterminated.
- `ParseRdlxNumber` (`Text/common_rdlio.cpp`, `FUN_0632bd50`): retail copies `Len + 1` characters into a stack buffer without a terminator, so its parse can run on into the stack. The port copies the same characters and terminates them.
- The BINI line buffer `GBiniLineScratch` (`Ini/common_ini.cpp`, retail `DAT_0658e800`): 0x2000 bytes (retail 0x100); the port cuts a longer value there.
- `StringIndex` (`Ini/common_ini.cpp`, `0631be30`): the field copy stops at 0x3ff bytes.
- `INI_Reader::FBiniFile::ReportMissingParam` (`Ini/common_ini.cpp`): the `sprintf` into 0x100 bytes.

Known places in Content.dll (files under `src/Content/`):

- `FGameSupport::OnBestPathRequest` (`Core/GameSupport.cpp`): the reply block has room for two more points than retail's. The cap test sits only at the top of the loop, so a leg that starts at point 98 writes point 99, 0x14 bytes past retail's block, and the reply reads it. The size sent is retail's; the overrun lands in memory the port owns.
- `FContentPlayerState::JoinMissionAsGroup` (`Core/PlayerState.cpp`): retail writes the flag at the found record or, when none matches, at `+0xc` of `end()`, past the vector. The port writes only a found record.
- `FContentShipBase::FollowDirectivesOf` (`NPCs/ShipBase.cpp`): retail treats an InstantTradelane directive like a Dock directive (both answer type 0x13) and writes `+0x124`, which lies past the 0x124-byte InstantTradelane object. The port does not make that write.

Known places in Server.dll: `CAccount::InitFromFolder` (`src/Server/server_account.cpp`). In retail the decoded name buffer lies directly below the raw one, so the terminator of a full 0x400-character read lands on the first raw character. The port's buffer has room for it. `Server_ReadWorldIni` (`src/Server/server_iserverimpl.cpp`): the `initial_world` value is copied with a bound.

Known places in ReadFile.dll: `FindFirst` and `FindNext` of the file system (`src/ReadFile/ReadFile.cpp`): the directory part of the pattern into the 0x104-byte stack buffer, and the file name into `cFileName` (at most `MAX_PATH - 1` characters).

Known places in RP9.dll (retail rp8.dll): `ConvIndexedGeneric` and `ConvSeqGeneric` (`src/RP9/RP9.cpp`, retail `FUN_06d21450` and its sequential counterpart), the generic vertex conversions. A vertex source descriptor has room for two texture coordinate sets. Retail loops over as many sets as the source format's count says and stores what it reads into two-element stack arrays, so a third set overwrites its own locals, among them the loop counter. The port stores into eight-element arrays and stops at eight; like retail, it reads the sets after the second from the memory behind the descriptor. With one or two sets, which is what the stock data uses on this path, both are identical.

Known places in freelancer.exe (files under `src/freelancer/Client/`):

- `NumberStringChild::Printf` (`Common/Fonts/font_string.cpp`): the buffer has one more byte, which holds a terminator. When the output does not fit, retail gets -1 and an unterminated buffer and reads the stack past it.
- `PageAccountSelect::Create` (`Interface/Pages/page_account_select.cpp`): the text key has room for its terminator; retail's 0x28-byte slot puts the terminator of a 0x28-character key into the next local.
- `NnArrivalText` (`NeuroNet/nn_arrival_text.cpp`): each `Show...` function reads its format with a count of 0x80 into a stack buffer of 0x80 bytes (0x40 wide characters) in retail. The port's buffer holds the 0x80 wide characters the count allows.
- `FormatShapeName` (`Common/mouse.cpp`, `FUN_00420620`): the `vsprintf` into the 0x18-byte stack buffer.
- `NnLoadSave::SetProperty` (`NeuroNet/nn_load_save.cpp`): the delete confirmation text; retail's `swprintf` has no count.

### Client: the video mode text is not formatted into itself

Status: permanent safety fix. Retail passes a buffer to `swprintf` as the output and as an argument of the same call, which the C library does not define.
Module: freelancer.exe (`src/freelancer/Client/NeuroNet/nn_preferences.cpp`, `NnPreferences::SetSliderOption` and `NnPreferences::RefreshRows`).

**Retail.** The text of the selected video mode is built in two steps: "width x height" first, then the colour depth is appended with `swprintf(Text, L"%ls x 32", Text)` or the `x 16` form (`0x004b1851`, `0x004b1113`). Output and argument are the same buffer.
**Port.** The first text is copied to a second buffer, and the second call formats from the copy.
**Why.** The result is the same text. The port does not depend on how the C library treats overlapping buffers.

### All modules: a missing element is not read through a list head, past an end or as another type

Status: permanent safety fix. Where nothing matches, retail reads memory that holds no element: the value slot of a list or map head, the element past the end of an array, memory past the end of an object, or an object as a class it is not. The port treats the case as "nothing found".

**Retail.** A lookup or a weighted pick that finds nothing goes on with the result anyway. For example, `CObject::Find` (Common.dll `062aeb00`) compares the id at `+0xb0` also for the objects of three lists whose objects are 0x9c bytes long, so it reads past their end.
**Port.** The case where nothing matches is tested, and the code goes on as described for each place: it skips, returns null, or stops.
**Why a player cannot see it.** With the stock data most of these cases are not reached; the list says where that is not known. Where retail reaches them, its result depends on memory that holds no element (a crash, or arbitrary values), so there is no defined behaviour to reproduce.

Known places in Common.dll (files under `src/Common/`):

- `CountLauncherBarrels` (`Equipment/common_celauncher.cpp`): the count of bound barrels stops at eight. Retail (`06299f60`, `06299580`, `06299630`) has no bound: with all eight bound it reads on into the members after the array (the gun's yaw joint) until it meets -1, and the count then decides power use, firing and ammunition checks. Only a launcher with eight bound barrels reaches it.
- `CObject::Find` (`Objects/common_cobject.cpp`): the port skips the entries of the class, equipment and dynamic asteroid lists. Retail can match one of them only through the memory after the object.
- `Reputation::set` (`Reputation/common_reputation.cpp`, `0631f260`): the loop that inserts the relations (`0631f3b0..0631f3d1`) has no exit in retail. After the test for a count of 0 it jumps back without a condition and reads past the array until the read faults. The port stops after the count. The only caller is the client's handler of `SETGROUPFEELINGS` (freelancer.exe `FUN_0053da90`), a packet that Server.dll never sends.
- `Reputation::LoadFeelings` (`Reputation/common_reputation.cpp`): retail does not test the group look-up for the end, so the `rep` lines of an unknown group go into the uninitialised map of the head node. The port skips those lines.

Known places in Content.dll (files under `src/Content/`):

- `RandEncPickWeighted` and its users `FRandEncTLParams::Spawn` and `FRandEncTLParams::SpawnLaneFormation` (`Encounters/RandomEncounters.h`, `Encounters/RandomEncounters.cpp`): when nothing is picked (an empty list, a weight sum of 0, a walk past the end), retail goes on with the uninitialised value of the list head and, in `Spawn`, frees the head itself. The port skips that formation, creates nothing, or leaves the ship classes empty. Whether stock data reaches this is not known.
- `FindNagSpeakerNpc` (`Missions/MissionAct.cpp`): retail `Act_NagGreet` and `Act_NagDistLeaving` read the value of the map head when the nag's npc has no `[NPC]` section; `Act_NagDistTowards` tests for that case. The port takes the branch of `Act_NagDistTowards` for all three.
- `FMissionObject::AttachRandEncNpc` (`Missions/MissionObject.cpp`): with nothing picked, retail passes the value slot of the list head as the formation; the port passes null.
- `PickWeightedCargo` (`NPCs/Cargo.cpp`): retail returns `end()` for an empty list, a total of 0 or a roll past the last sum, and every caller reads the good there. The port returns the last pick. Every caller passes a non-empty list with weights of at least 1, so the case is not reached.
- `FRandomMissionGenerator::PickTreePath` (`RandomMissions/RandomMissionGen.cpp`): for a weight sum of 0 retail returns the dword at the end of the vector (`06f9d28b`), the port null. `ChooseTreePath` dereferences either result, so both fault. Only a vignette tree whose weights sum to 0 reaches it.
- `PickRmBonusLoot` (`RandomMissions/RandomMissionLoot.cpp`, `FUN_06f564d0`): when candidates exist but their weights sum to 0, retail dereferences the end iterator; the port returns null. `BuildRmShipGroup` then reads the archetype through the result in both versions.
- `BreakFormationAtDock` (`SpaceSupport/DockQueues.cpp`, `FUN_06f6d920`): retail reads the leader's guide at `+0x178` whatever kind of ship the leader is; for a player's ship that is the low dword of `CalmSince`. The port reads a guide only from an NPC leader. When the leader's first directive is an InstantTradelane directive (its type is the same as a Dock directive's), retail copies it as a dock order together with 20 bytes past the end of the 0x124-byte object (`06f6db8f`). The order keeps the directive's own operation type 15, which the server's `SubmitDirective` (`06d5cbb0`) answers with 5 for a player's ship without sending anything. The port copies Dock directives only. Neither gives a dock order.
- `FRandomMissionObject::RemoveMissionPlayer` (`RandomMissions/RandomMissionObject.cpp`, `FUN_06f4c830`): retail erases the result of a map lookup without testing it for the end; the port erases by key.
- `FRandEncParams::SpawnFormation` (`Encounters/RandomEncounters.cpp`): with nothing picked, retail reads the ship classes of the list head; the port leaves them empty.
- `FContentBase::Load` (`Bases/BaseDB.cpp`): retail writes the faction of a `[BaseFaction]` npc through the `lower_bound` result whatever it is, so a miss writes into the head node, whose value nothing reads. The port skips that write.
- `ActGiveMb::Execute` (`Missions/MissionAct.cpp`, `LAB_06ecace0`): on an empty list retail writes `+0x0c` through the value slot of the head node; the port skips both writes.
- `FRandomMissionGenerator::PickOfferNode` (`RandomMissions/RandomMissionGen.cpp`): when no candidate is picked, retail returns the dword after the last candidate; the port returns -1.

Known places in Server.dll (files under `src/Server/`):

- `EqObj::light_fuse` (`Space/server_eqobj.cpp`): retail reads the value slot of the node that `find` returns, which on a miss is the head, and tests it for null. The port reads it only for a real node.
- `IServerImpl::Login` (`server_iserverimpl.cpp`, `06d450b0`): outside single player retail reads the client id of the session's slot at `Players + session * 0x418 - 0xd0` without a range test (`06d450ce`) and drops the login when it is not 0. The port looks the slot up with a checked accessor and treats a missing slot as one without a client. DirectPlay hands out no session id beyond the array.

Known places in EngBase.dll: `ApplyJointToLocal` (`src/EngBase/EngBaseEngine.cpp`, `FUN_06625560`). Retail calls through its seven-entry joint table (`0662aa84`) for any joint type other than -1 (`06625593`); the port returns 0 for a type outside the seven. Two further differences of this function have no effect: retail takes the destination matrix as a stack argument, which its only caller (`FUN_0661f250`, `0661f264`) sets to `+0x2c` of the instance, where the port takes it; and retail returns its result in AL only, which the caller tests as a byte.

Known places in freelancer.exe: `LookupClientLocationRoom` (`src/freelancer/Client/GameFlow/location_controller.cpp`). A location that is not in the map returns null; retail's inlined lookup does not test for a miss. `ClientFuse::Find` (`src/freelancer/Client/Space/Effects/client_fuse.h`): on a miss retail reads the value slot of the tree head, which is never initialised; the port returns null, which every caller tests.

Known places in dacom.dll: `RegIsWordChar` (`src/dacom/dacom_regexp.cpp`). Retail passes the character sign-extended to `isalnum`, so a byte above 0x7f gives a negative index into the character class table. The port passes the byte value; for ASCII the result is the same.

### Common.dll, rpclocal: freed memory is not used again

Status: permanent safety fix. Retail frees a block twice, or reads or steps through a block it freed. The port frees once and does not touch freed memory.

**Retail.** For example, `IVP_ListManager::SplitOffCoreGroup` (`FUN_06355890`) releases a friction record through `FUN_06347d50`, which unregisters, clears and deletes it (`06347d67`), and then reads the record, frees its buffer and deletes it a second time (`06355b5c..06355b7e`).
**Port.** Each block is freed once, and nothing reads it afterwards.
**Why a player cannot see it.** Where retail's sequence does not reach freed memory, both versions give the same result. Where it does, retail's result depends on the state of the heap, which the port cannot reproduce.

Known places:

- `IVP_ListManager::SplitOffCoreGroup` (`src/IVP/ivp_collision/ivp_listmanager_topology.cpp`): both branches for a manager left with fewer than two cores release the record once. They run when a friction group splits and one part keeps a single core; how often the stock game reaches them is not known.
- `NextMatching` and `PrevMatching` of the equipment traverser (`src/Common/Equipment/common_cequip.cpp`; retail `Traverse` `0629b440`, `ReverseTraverse` `0629b540`): retail keeps the list node and steps to its neighbour. The port keeps the equipment pointer and searches the list past it again. While the list does not change between two calls, both give the same element. When the element returned last has been erased, retail steps through the freed node and the port ends that list.
- `CArchGroupManager::Traverse` (`src/Common/Objects/common_carchgroup.cpp`, `FUN_062a15a0`): the port keeps the current key and steps with `upper_bound`. Retail keeps the node and increments it, which differs only when that node was erased between two calls.
- `FmtStr::operator=` (`src/Common/Text/common_fmtstr.cpp`, `FUN_0630dda0`): retail has no test for an assignment to itself and frees the chain it is about to copy. The port keeps the chain.
- `StyleCollection::set_style` (`src/Common/Text/common_renderdisplaylist.cpp`): retail reads the source list's first node before it erases the entry, so passing the entry itself walks freed nodes. The port reads it after the erase, and that case leaves the entry empty.
- `RenderDisplayList::operator=` (same file, `06325cb0`): retail leaks the old nodes and leaves both lists pointing at the same nodes, so destroying both deletes them twice. The port deletes the old node and clones the other list's node into the slot; the content after the assignment is retail's.
- `MarshalCharacterInfo` (`src/rpclocal/rpc_payload_ch2.cpp`): retail frees the shared copy twice from its stack list; the port has no such list.

### freelancer.exe, Deformable2: null tests that retail does not have

Status: permanent safety fix. Retail dereferences a pointer that is never null in the stock game. The port tests it and returns.

**Retail.** The functions below use the pointer at once. For example, the star glow loader `FUN_0050c950` opens the file and compares the strings without testing the path or the nickname, and the corona bake `FUN_0050d930` starts storing through `this`.
**Port.** A null pointer makes the function return (with failure, 0, or without the step).
**Why a player cannot see it.** In the stock game the pointers are valid, so the tests are never true. With a null pointer retail would crash.

Known places:

- `FStarGlowDesc::LoadFromIni`, `FSunEffectBody::LensGlowLoadFromIni`, `FStarFxChild40::LensFlareLoadFromIni`, `FStarFxChild40::SpinesLoadFromIni` (`src/freelancer/Client/Space/Environment/star_sphere.cpp`; retail `FUN_0050c950`, `FUN_0050d420`, `FUN_0050f3a0`, `FUN_0050fba0`): failure for a null path or nickname. The callers pass the ini path and strings read from the star ini.
- `SunBodyComputeCoronaFactor` (same file, `FUN_0050f2a0`): 0 for a null body; `FSunEffectBody::BakeCorona` (same file, `FUN_0050d930`): 0 for a null `this`.
- `FClientGameobj::ClearEquipFx` (`src/freelancer/Client/Space/Effects/client_equip_fx.cpp`, `FUN_00533080`): returns for a null list sentinel and tests every node, wrapper, previous and next pointer, which retail dereferences.
- `FDeformPart::Reset` (`src/Deformable2/DeformablePart.cpp`, `FUN_065f6760`): the first release of the LOD holder is skipped when the holder is null. Retail calls `FUN_065f17e0` on it without a test (`065f6791..065f6793`), which reads through it. Only a part that was constructed but never bound to a holder (a failed part load) reaches this.

### EngBase, Deformable2, RendComp, IVP: empty interface slots and unused results return a defined value

Status: permanent safety fix. Retail's empty slots return without writing EAX, so the caller receives whatever the register held. The port returns a fixed value.

**Retail.** The bodies are a bare `RET n`, or they call a function without a result and return. For example, the empty slots of the hardpoint component table are `06612160` (`RET 8`) and `06626ce0` (`RET 0xC`).
**Port.** These functions return `GR_GENERIC` (the hardpoint component slots) or 0 (all others).
**Why a player cannot see it.** A caller that ignores the result behaves the same. A caller that tests it takes in retail a branch that depends on a register left over from earlier code, which no build reproduces.

Known places:

- `FHardpointObject::DestroyInstance`, `UpdateInstance` and `Notify` (`src/EngBase/EngBaseHardPoint.cpp`), the empty slots of the hardpoint `IEngineComponent` table, `06612160` and `06626ce0`, and `FEngineObject::NoOp41` / `NoOp43` (`src/EngBase/EngBaseEngine.cpp`, `06626ce0`): `GR_GENERIC`.
- `FTypedChannel::Apply` and the other empty slots of the base channel table `066294ac` (`src/EngBase/EngBaseTypedChannel.cpp`; retail `0661b820`, `0661b810`, `06612160`, `0661ad30`): 0.
- `FEngineObject::AddRefHandle` (`src/EngBase/EngBaseEngine.cpp`, `LAB_066213b0`): 0 for an invalid or null handle, for which retail returns without writing EAX (`066213b7`, `066213bb`).
- `FDeformable::DestroyArchetype`, `DestroyInstance` and `Notify` (`src/Deformable2/Deformable.cpp`, slots 6, 9 and 12 of the `IEngineComponent` table `066010dc`, all `FUN_065f16a0`, `RET 8`), and `DuplicateArchetype` and `UpdateInstance` (slots 5 and 10, `LAB_065f1790`, `RET 0xC`): 0.
- `FEngineObject::SetFilesystem` (`src/EngBase/EngBaseEngine.cpp`, `FUN_0661fee0`): `GR_OK`; retail returns what the last `AddRef` or `Release` left in EAX, or the old pointer.
- `FRenderManager::DestroyArchetype` (`src/RendComp/RenderManager.cpp`, `LAB_06c327a0`): 0; retail returns EAX as the erase helper left it.
- `IVP_SurfaceManager_Polygon::get_mass_center` (`src/IVP/ivp_physics/ivp_surman_polygon.cpp`, `0634ac70`): the out pointer; retail leaves the bits of the last copied float in EAX. No caller reads the result.
- `DestroyHandle` of the tri-mesh and sphere-mesh plugins (`src/RendComp/TriMeshPlugin.cpp`, `src/RendComp/SphereMeshPlugin.cpp`; retail `FUN_06c21510`, `FUN_06c29b90`): 0. Retail calls the destructor and `free` for a valid handle and does not set EAX itself on any path (`06c2152e`, `06c29bae`).

### Server.dll: `pub::Reputation::GetAttitude` and `SetAttitude` return -3 for an unknown second vibe

Status: permanent safety fix. For an unknown second vibe retail returns a leftover value (an address, or the bits of a float). The port returns -3.
Code: `src/Server/server_pubrep.cpp` (`pub::Reputation::GetAttitude`, `pub::Reputation::SetAttitude`).

**Retail.** `GetAttitude` (`06d5f4e0`) calls Common's `Reputation::Vibe::AttitudeTowards` and maps its result: 0 to 0, -1 to -2, -2 to -3 (`06d5f50e..06d5f516`). Any other result is replaced by its third stack argument, the address of the caller's `out_attitude` (`06d5f518`). `SetAttitude` (`06d5f520`) maps the result of `AdjustAttitude` in the same way, and any other result is replaced by the bits of its float argument `attitude` (`06d5f57d`), which is 0 for an attitude of 0.0, the value of success. Common's two functions return 0, -2 when the first vibe is unknown, and -3 when the second vibe is unknown (`src/Common/Reputation/common_vibe.cpp`), so an unknown second vibe reaches the last case.
**Port.** Both functions return -3 for that case. The other results are retail's.
**Why a player cannot see it.** No caller in the game reads the result: Content.dll discards it at every call. Only a server plugin that calls the exports sees the value.

### gundll.dll: an end tag is refused before its terminator would be written past the text

Status: permanent safety fix. Retail writes two zero bytes up to about 250 bytes behind a received text and damages the heap. The port refuses the message.
Code: gundll.dll (`src/gundll/GunXmlParser.cpp`, `CXmlLexer::EndTag`).

**Retail.** The end tag reader (`0x1002ee70`) takes the tag's name position after it has read the next token (`0x1002eeb4`). When that token is `"` or `/>` its start has replaced the name's, while the length is still the name's, and the handler writes its terminating NUL (`0x1001cf13`) at that start plus the name's length. At the text's end plus 0 or 1 characters the write lands in the end tag word of the library's own heap block, which nothing checks; beyond that it writes outside the block. With a name of eight characters the heap was damaged (`c0000374`).
**Port.** The reader refuses the end tag with `0xC1121C02` (tags do not match) when the write would fall beyond the text's end plus 1. Up to that point it does what retail does, including retail's result when the name matches. The message is dropped as any malformed message is. The refusal records no error position; the receive path does not ask for one.
**Why a player cannot see it.** A list server sends well-formed XML, which has no such end tag. Only a malformed message from a list server reaches the case, and retail damages its heap there.

### gundll.dll: sibling elements are read in a loop and binary values are decoded into a heap buffer

Status: permanent safety fix. Retail's stack can overflow on very large elements. The port uses a loop and a heap buffer.
Code: gundll.dll (`src/gundll/GunXmlParser.cpp`, `CXmlLexer::ChildElement`; `src/gundll/GunMessageFields.cpp`, `GunReadBlob`).

**Retail.** The grammar reads the next sibling element by calling itself again (`0x1002ec10`, `0x1002ec44`): two calls deeper per sibling, so about 45,000 siblings exhaust a 1 MB stack. The reader of a binary value (`0x1002e100`) decodes into a stack buffer of the value's length (`_alloca`, `0x1002e158`), so a value of about a million characters overflows the stack.
**Port.** The siblings are read in a loop that takes the same tokens and gives the same results. The binary value is decoded into a heap block of the same size, freed on every path; the only new result is `E_OUTOFMEMORY` when the block cannot be allocated.
**Why a player cannot see it.** The client reads the size of a received message as 16 bits (`0x1002fc44`), so a message holds at most 0xffff bytes: about 16,000 siblings and a stack buffer of at most 64 KB, which retail handles. Neither overflow can be reached from a list server; the port gives the same result for every input that can.

### gundll.dll: a block is freed once

Status: permanent safety fix. Retail frees a property record twice, or a text block twice when memory runs out. The port frees each once.
Code: gundll.dll (`src/gundll/GunAttributes.cpp`, `CGunAttributeTable::SetAttribute`; `src/gundll/GunMessages.cpp`, the message's text rendering).

**Retail.**
- `SetAttribute` (`0x1001b280`) with the name of an existing property and a value of 128 characters or more: the value setter refuses the value (`0x1001b200`, `0xC1120005`), and `SetAttribute` then frees the record (`0x1001b3b7`) and leaves it linked in the table (`0x1001b2fd`). A received HostData whose item names a property twice, the second time with such a value, is read by `0x1002c970`, whose clean-up frees the record a second time.
- The rendering of a message into UTF-8 (`0x1001c490`) frees its first buffer when it is too small and keeps the freed pointer; when the second, allocating conversion fails as well, it frees the pointer again (`0x1001c5dd`).
**Port.** `SetAttribute` returns the same `0xC1120005` and keeps the property with its old value: the failed call changes nothing. The rendering clears the pointer after the first free.
**Why a player cannot see it.** The dedicated server sets each property once per session, and a list server does not send HostData to a client. The rendering case needs the process to run out of memory.

### gundll.dll: the rest of a received text block is cleared before it is parsed

Status: permanent safety fix. Retail's reader can read characters of its text block that were never written. The port clears them.
Code: gundll.dll (`src/gundll/GunMessageFactory.cpp`, `GunParseMessage`).

**Retail.** The receive path (`0x10008e60`) converts the message's `Size` bytes of UTF-8 into a block of `Size` UTF-16 characters and parses `Size` characters (`0x10008eb8`). The converted text is shorter when the data holds a NUL byte or characters of several bytes; a value or text that runs to its end then makes the lexer read the unwritten rest of the block. The reads stay inside the block, but the result depends on what the heap held.
**Port.** The rest of the block behind the converted text is cleared before the parse.
**Why a player cannot see it.** A well-formed message ends its root element before the rest of the block; only a message cut inside a value or a text reaches it.

### gundll.dll: the transport record loops stop when the offset does not move forward

Status: permanent safety fix. Retail never returns for certain received data. The port stops reading the message.
Code: gundll.dll (`src/gundll/GunNetClient.cpp`, `CGunDP8Client::HandleEvent`; `src/gundll/GunNetShared.cpp`, the reply data strip and the record reader).

**Retail.** Received data is a sequence of records, each starting with a 16-bit type; types below 1000 are transport records (`GunHandleTransportRecord`, `0x10033230`). That function returns 0 for the types 2 to 999, and for a clock record 8 plus the 16-bit sum of its offset and length fields, which is `0x10000` for a sum of `0xfff8`. The three loops over the records compare a 16-bit offset: the loop over a received message (`0x1002fc94..0x1002fce7`), the strip of the connect reply data (`0x100337d0`) and the record reader (`0x10034390`). A record of type 2 to 999, or such a clock record, leaves the offset where it is, and the loop never ends on the thread that dispatches: the client's main thread, or the dedicated server's list thread while it holds the application lock. A message of one byte does the same: the type takes its high byte from behind the message, and when that byte is 0 to 3 the type is below 1000. With clock records that carry data retail also allocates a record reader per turn and never frees it, so memory grows without bound.
**Port.** Each loop ends when the 16-bit offset does not move forward. The rest of the message is dropped; the buffer goes back to DirectPlay as on the normal path, and the records before the stop are handled as in retail.
**Deliberate difference.** A clock record whose length reaches past the end of the 16-bit range moves the offset backwards. When the offset comes back to a place already visited, retail loops for ever and the port stops. When it lands inside the data of an earlier record that was not visited as a record, retail reads those bytes as records and can deliver a message from them; the port stops there too. A legitimate sender cannot produce this: it needs a record that claims more bytes than the message holds (at most 0xffff).
**Not changed.** A record head at the end of a message is still read up to 7 bytes past its data, as in retail; no write follows, and no fault was seen.
**Why a player cannot see it.** A list server needs no transport records and sends none; its messages start with `<` and a letter. Only a malformed or hostile message reaches these cases, and there retail hangs.

### gundll.dll: the reply data strip does not let the size wrap

Status: permanent safety fix. Retail subtracts more than the data holds and then reads past the reply data. The port takes the data as consumed.
Code: gundll.dll (`src/gundll/GunNetShared.cpp`, the strip of the connect reply data).

**Retail.** After the transport records at the start of connect reply data, the strip (`0x100337d0`) subtracts the 16-bit offset it reached from the size (`0x10033804`), also when the last record claimed more bytes than there are. The size then wraps (for example to `0xffffffd8`), and the reader the glue builds over it (`0x10008c00`) reads past the reply data and does not end.
**Port.** When the offset exceeds the size, all of the data counts as consumed.
**Why a player cannot see it.** A list server sends no reply data with its accept. Only reply data whose records overrun it reaches the case.

### gundll.dll: what a list server can make the library leak is freed

Status: permanent safety fix. Retail leaks a record reader per clock record and a session key per further key exchange. The port frees both.
Code: gundll.dll (`src/gundll/GunNetClient.cpp`, the clock record handler; `src/gundll/GunConnection.cpp`, `CGunConnection::OnConnectRes`).

**Retail.**
- The clock record handler (`0x100309b0`) allocates a 0x14-byte record reader (`0x10030c16`) and hands it to the glue (`0x10008320`), which does not keep it; nothing frees it.
- The ConnectRes handler (`0x100070b0`) stores the new session key over the earlier one (`0x10007249`) or clears it after a failure (`0x1000716f`) without destroying it. Every further key exchange of the same object, after a reconnect or a repeated ConnectRes, leaks one CryptoAPI key, about 0.9 KB of process heap.
**Port.** The reader is freed after the glue's call. The earlier session key is destroyed after the new key is derived and before it is exported; a failure before that point keeps the earlier key, as retail does. Results, state and the sent texts are retail's; the only further call is one `CryptDestroyKey`.
**Why a player cannot see it.** A list server sends no clock records. The key leak grows by less than a kilobyte per reconnect.

## Same behaviour, different source

### `Acquire3DMathEngine`: one shared cache instead of per-translation-unit statics

Status: permanent. Source simplification: the engine keeps no state, so the shared cache gives the same results as the per-file caches.
Module: Common.dll.

The retail function (`0x06391cf0..0x06391d28`) does not cache. Every call builds an AGGDESC and calls `DACOM_Acquire` and `CreateInstance`. In retail the cache lives at the call sites, as 25 file-level statics in separate translation units.

In the port none of the 114 call sites cached. The cache is one `static` variable inside `Acquire3DMathEngine` (`src/Common/Physics/common_csys.cpp:729`). The observable difference: retail may hold up to 25 references to the engine, and the port holds one.

### Server, Content, alchemy: one math engine per module instead of one per source file

Status: permanent. Source simplification: the engine keeps no state, so one instance per module gives the same results as one per source file.
Code: `Server_MathEngine` (`src/Server/server_createinfo.cpp`), `ContentMathEngine` (`src/Content/Core/Content.cpp`), `Shared3DMath` (`src/alchemy/alchemy_common.cpp`).

**Retail.** Every source file that needs `I3DMathEngine` keeps its own file-static pointer and inlines the lazy fetch at each use: `if (ptr == 0) ptr = <create "3DMathEngine">`. Server.dll has twelve such pointers (for example DAT_06d8d7f8 for Observer.cpp, DAT_06d8d868 for SpaceObj, DAT_06d8da08 for StarSys.cpp), Content.dll fourteen, alchemy.dll seventeen. Each fetch is a separate `ICOManager::CreateInstance`, so a module holds up to that many engine instances. None is released.
**Port.** One accessor per module with one lazily created instance. These are gone: the per-file pointers, their inlined fetches, and the three copies of the matrix-to-quaternion helper in Server (`Observer_`, `SpaceObj_`, `Server_MatrixToQuat`). The alchemy function `FFxEmitterBase::SubmitParticle` has no engine-slot reference parameter any more. It only used the parameter for the fetch.
**Why.** The previous code had about 70 copies of the same four lines. The engine is used as a stateless calculator, so which instance answers makes no observable difference. Only the number of instances differs: one per module instead of one per retail source file.

### SoundManager: archetype map — linear array

Status: permanent. Same behaviour, different representation: an array sorted by id instead of a red-black tree.
Module: SoundManager.dll.

Retail keeps the sound archetype map in a red-black tree (`+0xF8`). The port uses an array sorted by id: insertion adds ascending ids and removal shifts the rest. The traversal order and the result of any lookup therefore match the tree. For example, `FSoundManager::DestroyAllArchetypes` (`src/SoundManager/SoundManager.cpp:1719`, = `FUN_06ee4800`) destroys the archetypes in ascending id order. Only the representation differs.

### PerfOptions: the option registry as an array, option records without a vtable

Status: permanent. Same behaviour, different representation. The behaviour of the options matches retail: order, values and apply bodies.
Module: freelancer.exe / Client (`FUN_005b38d0` / `FUN_005b3ec0` / `FUN_005b40f0`). Comments in `perf_options.h` refer to this entry.

- **Registry.** In retail it is a `std::list` filled by static initializers (`FUN_005b3520`, 36 registrars in the `_initterm` XC slots `0x0060f000..0x006101bc`). The port uses a static array `G_Options` (`src/freelancer/Client/Core/perf_options.cpp:299`) in the same order. The apply walk (`FUN_005b40f0`) and the save walk (`FUN_005b3ec0`) therefore match. `GetPerfOptionSlot` indexes `G_Slots` without a bounds check, like `FUN_005b3510` @ `0x005b3514`.
- **Option record without a vtable.** The retail object is 0x1c bytes: vtable, name, IDS name, IDS description, value, "applied", callback. Slot 0 ("value read") of all 36 options is `0053e4a0`, which is `RET 4`, so the port has no such function. Slot 1 is the option's apply function, or the adapter `004c7160` to the callback at `+0x18`. In the port it is the `Apply` field of a `G_Options` row (`perf_options.h`, `FPerfOption`).
- **Registry teardown.** `FUN_005b4050` @ `0x005b22c3` is not ported. It only frees the heap memory of the options and nodes, and the end of WinMain does not read the registry (comment in `main.cpp:555`).

### Shading, ximage, system, SoundManager, luaprofile, Thorn: one source definition of the component-factory base

Status: permanent. Same behaviour, different representation: one source definition instead of one copy per module.
Code: `FDacomComponentFactory` (`src/include/dacom_factory.h`).

**Retail.** Every DACOM module carries its own QueryInterface, AddRef and Release for its 0xC-byte factory {vtable, RefCount, Name}:

- shading.dll: LAB_06eb1050 / 06ecb930 / FUN_06eb1090 (shared by its 21 factory vtables).
- ximage.dll: LAB_06f82370 / LAB_06f823b0 / FUN_06f823c0.
- system.dll: LAB_06f11830 / FUN_06f11870.
- soundmanager.dll: LAB_06ee8290.
- luaprofile.dll: LAB_068018e0.
- thorn.dll: its factory slots.

The bodies agree:

- QueryInterface sets `*Out = 0`, compares 0x17 bytes with "1.11_IComponentFactory" (no null tests), then sets `*Out = this` and calls AddRef.
- Release saturates at 0, resets the count to 1 and frees the block with operator delete.

**Port.** One inline definition in `src/include/dacom_factory.h`. The factory classes of each module derive from it (Shading's `FComponentFactory` is an alias of it). The earlier ports had written the IID test four ways (strncmp over sizeof, strcmp, a byte loop, a 23-byte loop). All of them are the same exact match.

The IID compare helpers of the modules are likewise one pair of inline functions, `Iids::Equal` and `Iids::EqualNoNullTest`, in `src/include/dacom_iids.h`. They replace the helpers of Deformable2, EngBase, flmaterials, RendComp, RP9 and Shading (null-tolerant) and of SoundManager, SoundStreamer and alchemy (without the null test). Retail inlines that compare at each call site.

**Why.** Six copies of the same three functions. The header is compiled into each DLL, so every binary still has its own copy of the code and the same vtable layout. Only the source is shared.

Some modules differ from the base and do not use it:

- flmaterials: null-tolerant IID compare.
- EngBase: null tests in QueryInterface, and Release frees with `free`.
- Deformable2: null tests.
- RendComp: 0x10-byte factory with a create callback.
- alchemy: the factory holds a component spec.
- ReadFile: Name before RefCount, and its QueryInterface adds a reference on another face.
- RP9: null test of Out, and Release clears its global.
- SoundStreamer: `memcmp` over 0x17 bytes, which reads all 23 bytes of Iid.

### Content.dll: end-of-list check for objectives instead of stepping through the ring node (CONTENT-OBJECTIVE-END-ITERATOR)

Status: permanent. Same behaviour, different representation: an end-of-list check in place of stepping through the ring node.
Code: `src/Content/RandomMissions/RandomMissionMachine.cpp` (`FRmRuntimeMachine::UpdatePlayerObjectives`, `First != List.end()` around line 1305).

**Retail** (`LAB_06f8b330`). `06f8b35e` reads the first node. When there is no ship, `06f8b376 MOV EAX,[EAX]` moves to the next node without checking for an empty list. The comparison with the end is only at `06f8b37c`. For an empty ring list the sentinel node points to itself, the position stays at the end, and the objectives update continues.
**Port.** `First != List.end()` is added before `++First`. On a non-empty list the first node is skipped as in retail. On an empty list `end()` is kept and the rest of the function runs. Modern STL forbids `++end()`, and a direct translation gave a Debug assert when a captured person was delivered after docking. There is no early exit from the mission update.

### Common.dll physics step: x87 intermediates held in a `double`, angles can differ in the last bits

Status: permanent. Same behaviour, different representation. The result of a trigonometric call inside the physics step can differ from retail's in the last bits.
Code: `src/include/x87_trig.h` (`X87Sin`, `X87Cos`, `X87Tan`, `X87Atan` and the `...F` variants), `src/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`).

**Retail.** `FUN_06360a40` sets the x87 precision control to a 64-bit significand for the whole simulation step. Retail inlines `FSIN`, `FCOS`, `FPTAN` and `FPATAN` at each call site. An intermediate value that feeds the instruction stays in an x87 register at 64 bits.
**Port.** The helpers execute the same instruction and round the result once, to the width retail stores it at. Their argument is a `double`, though. A value that retail keeps in a register at 64 bits reaches the instruction rounded to 53 bits, because the compiler has no 80-bit type. An angle that comes out of a trigonometric call inside the step can therefore differ from retail's in the last bits (up to about 11 bits of retail's 64-bit significand are not in the argument). Outside the step, the precision control rounds such values to 24 or 53 bits, and a `double` holds them exactly. No visible effect is known. A physics run does not reproduce retail's values bit for bit.
**Why.** Holding the values at 64 bits would need 80-bit arithmetic in the source, which the compiler does not offer.

### alchemy.dll: sine and cosine of the particle angle on CPUs without SSE come from the CRT

Status: permanent. Same behaviour, different source. On a CPU without SSE a billboard corner can differ from retail's in the last bits.
Code: `src/alchemy/alchemy_common.cpp` (`ComputeSinCosFpu`).

**Retail.** `FUN_0623f6b0` computes the cosine and sine of a particle's angle with `FCOS` and `FSIN` and stores them as floats. It is used only when the CPU has no SSE; otherwise `FUN_0623f590` (the SSE polynomial, reproduced as `ComputeSinCosSse`) is used.
**Port.** `ComputeSinCosFpu` calls `std::cos` and `std::sin` on the float angle. For angles below 2^63 in magnitude the cosine is the same, and the sine differs for four angles (two under a 53-bit precision control) by one unit in the last place, at most 6e-8. For larger angles `FSIN` and `FCOS` return the angle unchanged, the CRT functions a value between -1 and 1. The values only scale the corner offsets of billboards. Every CPU that runs the supported Windows versions has SSE, so the function is not reached there.
**Why.** The x87 instructions have no C++ form with the same result bits.

### Thorn camera property animation: fields interpolated with the progress rounded to float

Status: permanent. Same behaviour, different representation. An interpolated camera field can differ from retail's in the last bits when the x87 precision control is wider than 24 bits.
Code: `src/Thorn/ThornEvent.cpp` (`InterpolateCameraProps`, called from `FThornEvent::TickCameraPropAnim`).

**Retail.** The CAMERA PROP ANIM tick keeps the event's progress, an 80-bit x87 value, in a register and computes each selected field (field of view, aspect, near and far clip distance) as `(target - captured) * progress + captured`. Only the field is stored as float.
**Port.** The progress is rounded to float first, and each field is computed from that float in C++. Under the client's 24-bit precision control the progress has at most 24 significant bits, and the fields are identical to retail's. Under a 53- or 64-bit precision control a field differs by at most 1.2e-4 for values below 2048, and by up to 2.4e-4 with a directed rounding mode; relative to a field that lies near zero by cancellation, up to 6.6e-3. The fields set the field of view and the clip distances of the Thorn camera (the aspect is stored only) and the cameras linked to it.
**Why.** The 80-bit progress has no C++ type, and the interpolation in C++ takes it as float.

### flmaterials.dll: the wire colour bytes are converted with a C++ cast

Status: permanent. Same behaviour, different source.
Code: `src/flmaterials/MaterialImpl.cpp` (`FlmWireColorByte`).

**Retail.** `066fb320..066fb32c` multiplies a colour component of the wire materials by the double 255.0 under the caller's rounding mode and calls `_ftol`, which truncates the product to 64 bits. The low byte is the colour channel; there is no clamp.
**Port.** The product is cast to `long long`, which the compiler implements with the CRT's `__ftol2` (see [crt_compat.md](crt_compat.md)), and the low byte is kept. The byte is the same as retail's for every float in every precision and rounding mode.
**Why.** The cast is the C++ form of the `_ftol` call.

### Thorn, Shading, IVP, network codecs, sound: floating-point code in C++ that differs only on inputs or x87 modes the game does not produce

Status: permanent. Same behaviour, different source. A result can differ from retail's only for the inputs and x87 modes listed below, none of which the game produces.
Code: `src/Thorn/SplineMath.h`, `ParamCurve.cpp`, `SplinePath.cpp`, `ThornEvent.cpp`, `ThornLua.cpp`, `ThornSceneHelpers.cpp`, `lua32/src/lobject.c`, `lua32/src/lvm.c`, `lua32/src/lib/lmathlib.c` (`math_sqrt`); `src/Shading/TextureLibrary.cpp` (`PlaybackDuration`, `AdvancePlayback`); `src/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`); `src/RemoteCommon/remote_packet_codecs.cpp` (`RPCUpdateQuantize`); `src/freelancer/Client/Common/Audio/sound_arch.cpp` (`FSpatialSource::Update`).

**Retail.** These functions use x87 instructions directly.
**Port.** They are C++ expressions of the same operations in the same order, compiled to x87 code (`/arch:IA32`). For every other input the results and the raised exception flags are retail's. The exceptions:
- A signalling NaN meets another NaN in one operation (Thorn vector, quaternion and interpolation helpers, the curve tangents): the resulting NaN can have another payload or sign. Arithmetic, Lua numbers and `atof` produce only quiet NaNs.
- Under a 24-bit precision control, a count of 2^31 or more: Shading `PlaybackDuration` (the frame count), Thorn `SampleParameter` with a step other than 0.0625 (every caller passes 0.0625), `GetLightDoubleProbe` (the index). The counts are sizes of containers in a 32-bit process.
- Under a 64-bit precision control: Shading `AdvancePlayback` compares and stores the elapsed time rounded to double, and Thorn `CrossLookAtVector` can round a product once more. The game sets that precision only inside the physics step, which runs no Shading or Thorn code.
- `simulate_variable_time_step` sets the 64-bit precision with `__control87_2`, which leaves a caller's control word with the reserved precision encoding 01 unchanged. Nothing in the game or the CRT sets that encoding.
- Lua `math_sqrt` differs by one unit in the last place under a directed rounding mode. The game leaves round-to-nearest set while scripts run.
- With x87 exceptions unmasked (the client's `+X` switch, FLServer's exception option) the same inputs trap, but the trap can come at another instruction, and with another exception code when several operands fault (for example in the position update of a sound source). The UPDATEOBJECT quantizer (`RPCUpdateQuantize`) can store the packet's write pointer before or after the trap. Lua's number parser (`LuaParseSignedNumberObject`) has no `FWAIT` after its store, so a pending trap is reported at the next x87 instruction. The process ends at the trap in both forms.
**Why.** An exact form for these inputs would need the instructions as assembly.

### Float copies through the x87 stack are plain assignments

Status: permanent. Same behaviour, different source. A copied float can differ from retail's only when it holds a signalling NaN.
Code: `src/Thorn/ParamCurve.cpp` (`ConstructHermiteRecord`, `FParamCurve::ReplaceKey`), `src/Thorn/ThornEvent.cpp` (`ReadColumn`, `ApplyPsysSparam`), `src/Thorn/ThornLua.cpp` (`ReadVec3Complete`), `src/Thorn/ThornSceneHelpers.cpp` (`Transpose9`), `src/Shading/TextureLibrary.cpp` (the frame rectangles in `FTextureLibrary::LoadLegacyTextureRecord`), `src/Shading/Material.cpp` (`ReadSinglePassWord`), `src/RemoteCommon/remote_packet_codecs.h` (`CRPCWireStream::PutFloat`, used by every encoder that writes a float field), `src/RemoteCommon/remote_server_channel_codecs.cpp` (`RPCServerCreateObjectRead`, `CDAPDamageSpaceObj::Decode`, `RPCServerEquipHandleFromVector`, and the double of `CServerCharSelectVerifiedPacket::Encode`), `src/RemoteClient/ClientImpl.cpp` (`CClientImpl::SendCommonPlayerTradeAddTradeEquip`), `src/RemoteClient/ClientImpl_serverchannel.cpp` (`RPCServerCharacterRecordFromInfo`, `CClientImpl::SendServerSetAddItem`, `SendServerAdjustAttitude`, `SendServerSetHullStatus`, `SendServerObjectCargoUpdate`, `SendServerSetMusic`, `SendServerSendComm`), `src/RemoteClient/RemoteClient_dispatch.cpp` (`DispatchClientPacket`, the UPDATEOBJECT throttle), `src/RemoteServer/IServerImpl.cpp` (`ReqHullStatus`, `ReqAddItem`, `ReqModifyItem`, `AddTradeEquip`, `ReqDifficultyScale`), `src/RemoteServer/RemoteServer_main.cpp` (`RPCHandleIncomingPacket`, UPDATEOBJECT), `src/RemoteServer/RemoteServer_serverchannel.cpp` (`RPCHandleServerPacket`), `src/rpclocal/rpc_wire_fields.cpp` (the double of `CServerCharSelectVerifiedPacket::Encode`), `src/freelancer/Client/GameFlow/room_camera.cpp` (`RoomCameraSetZNearValue`).

**Retail.** These functions move a float (in two places a double) by loading it onto the x87 stack (`FLD`) and storing it (`FSTP`). A signalling NaN is stored as a quiet NaN, and the load raises the invalid-operation flag, which traps when x87 exceptions are unmasked (the client's `+X` switch, FLServer's exception option).
**Port.** The copy is a C++ assignment. The compiler emits `FLD`/`FSTP` as retail does, or an integer move, which keeps a signalling NaN as it is and raises no flag. The Debug builds always use `FLD`/`FSTP`. Every value other than a signalling NaN is stored with the same bits. Where the copied value later enters arithmetic or a comparison (the columns that `ReadColumn` reads feed the cross product in `BuildAxisFrame`), a signalling NaN is quieted and raises the flag there. Arithmetic, Lua numbers and the text conversions never produce a signalling NaN. Raw words read from a file (the frame rectangles and single-pass words of Shading), uninitialised memory (a matrix column that `BuildAxisFrame` leaves unwritten) and the float fields of a received packet can hold one.
**Why.** An exact copy of a signalling NaN needs the instructions as assembly or a bit-level emulation.

### Star lens flare: bead and spine vectors grow in other steps than retail's, the bead draw order follows heap addresses

Status: permanent. Same behaviour, different source. The draw order of the beads can differ from retail's for the same star.
Code: `src/freelancer/Client/Space/Environment/star_sphere.cpp` (`FlarePushBead`, `SpinesPushElem`, `FStarFxChild40::LensFlareLoadFromIni`).

**Retail.** The bead pointer vector (`FUN_00537260`) and the spine record vector (`FUN_005126f0`) grow like the VC6 vector: the new capacity is the size plus the larger of the size and one (1, 2, 4, ...). Each bead is a separate heap block. After loading, the bead pointer list is sorted by pointer value (`FUN_00512b00`), so the beads are drawn in the order of their heap addresses.
**Port.** The vectors start at a capacity of four and double, with hand-written copy loops. Each bead is still a separate heap block, and the list is sorted by pointer value as in retail. The heap calls in between differ from retail's, though, so the allocator can place the blocks in another order. The beads of a star can then be drawn in a different order than in retail. They are additive highlights, so the difference is a barely visible change in the image where they overlap.
**Why.** The order follows from the state of the allocator, which the port cannot reproduce.

### Client: the sound archetypes' memory is freed at shutdown

Status: permanent. Same behaviour; the port frees memory that retail leaves to the end of the process.
Module: freelancer.exe (`src/freelancer/Client/Common/Audio/sound_arch.cpp`, `ShutdownClientSoundArch`, retail `FUN_0042b4d0`).

**Retail.** At shutdown every sound archetype is released until its count is 0, and the set is emptied. The archetype objects and the file data they hold stay allocated until the process ends.
**Port.** After the same releases, the port frees each archetype's file data and the archetype object, then empties the set.
**Why.** The memory is the port's own allocation and nothing uses it after this point. Freeing it changes nothing that a player can notice and keeps the memory checker's report of the debug builds free of these blocks.

### Cameras: mixed calling convention in the camera table

Status: permanent. Same behaviour, different representation: the two calling conventions are declared per slot.

The retail camera vtable mixes two calling conventions.

- Slots `0x00..0x44` take `this` as an explicit stack argument. They start with `MOV EAX,[ESP+4]`, and the call `push edi; call [ecx+0x18]` at `0x0051b431` confirms it.
- Slot `0x48` (`LAB_0040f5d0`, `RET 4`) is `__thiscall`. It does not read `this`, and its only stack argument is the output vector.
- Slot `0x4c` (`FUN_0040f5f0`, `RET 8`) is `__thiscall`. The call is `mov ecx,this; push value; push key` at `0x0051b3fe`.

The port declares the slots up to `0x44` as `DACOM_API` (stdcall). It declares `GetVelocity(float* Out3)` and `SetProperty(Key, Value)` as ordinary virtual (thiscall) methods in `src/freelancer/Client/Space/Cameras/space_camera.h` (lines 11-13 and 44-62). The implementations are `FSpaceCamera::GetVelocity` (`space_camera.cpp:1058`) and the 0x48/0x4c overrides in GameCamera. Binary compatibility with retail is not a goal here. The goal is to match what each slot does.

### Server.dll: chat commands on std::wregex instead of GRETA

Status: permanent. A library substitution that gives the same matches as retail's GRETA for its single use.
Code: `src/Server/server_chat.cpp` (`ChatCommand_Make` :354 = `FUN_06d18ac0`, `FChatCommand::match` :359 = `FUN_06d18be0`, `Server_SubmitChat` :556..).

**Retail.** `IServerImpl::SubmitChat` (`0x06d191b0`) builds a table of eight commands (`{rpattern*, callback}`, `new rpattern(wstring, 0x8000, 0)`) on a statically linked GRETA (`FUN_06d1be80`, `FUN_06d1f300`, matchers `LAB_06d2b200`…`LAB_06d2b610`, character classes via `iswctype`).
**Port.** `std::wregex` (ECMAScript) with `std::regex_search(..., match_continuous)` over `std::wcmatch`. GRETA is not ported. The patterns are the same (`.rdata` `06d6898c`…`06d6888c`): `^echo\s+(.*)`, `^(invite|i)\s+(.*)`, `^(join|j)\s+(.*)`, `^(leave|lv)`, `^(universe|u)\s+(.*)`, `^(system|s)\s+(.*)`, `^(local|l)\s+(.*)`, `^(group|g)\s+(.*)`. Some adjustments keep the GRETA behaviour:

- `.` becomes `[^\n]`, because GRETA with `0x8000` fails only on NUL and `'\n'`.
- `\s` becomes a class of 0x09–0x0D, 0x20 and codes ≥0x100 with C1_SPACE (`ChatCommand_SpaceClass()`).
- `match_continuous` is used instead of MSVC's multiline `^`, because GRETA's `^` is the start of the text only.
- Case is significant.
- The patterns are not freed on unload (as in `FUN_06d18a60`).

**Unwritten gate variable (safety fix).** The test that lets a message through to the command pass is `CMP [ESP+0x24],ESI` (`.text:06d193f8`). It reads the uninitialised third output argument of `BinaryRDLReader::extract_text_from_buffer` (Common `0632a8a0` does not write it). The port sets `DecodedSize = 1` (`server_chat.cpp:611`), and the test reduces to `GChatText[0] == '/'` (`.text:06d19402`). The comment at `0x06d191b0` names the undefined read.

## Left out

### FLServer: `DebugLib.dll` is not built and not loaded

Status: permanent. A library of the original that the port leaves out.
Module: FLServer.exe (`bin/dacomsrv.ini`, section `[Libraries]`).

**Retail.** `dacomsrv.ini` lists `DebugLib.dll` between `Thorn.dll` and `RP9.dll`, so the dedicated server loads it. The client's `dacom.ini` does not list it. The library is a general developer library (version resource "Digital Anvil Component Libraries" 1.11.173): a TCP channel for debug messages (`DebugServer`, `DebugClient`, `GenericDebugMessage`) and a small HTTP server (`HTTPServer`, with an HTML builder). When it is loaded, its `DllMain` calls `WSAStartup` and registers seven component factories (`0x065D2350`); at unload it calls `WSACleanup` (`0x065D24AE`). It opens no socket and starts no thread by itself. No module of the original names any of its components or interfaces, so nothing creates them, and no setting switches them on.
**Port.** The library is not built, and `bin/dacomsrv.ini` does not list it. The server therefore runs without the seven unused factories and without the library's `WSAStartup` / `WSACleanup` pair.
**Why.** The library has no effect in the original game. Its listeners, if a module created them, would accept connections on all network addresses without authentication, and its message handling has memory errors. With the entry kept and the file missing, DACOM's `AddLibrary` logs "unable to find dll 'DebugLib.dll'" at every server start.

### gundll.dll: interfaces and message types the game never reaches are not rebuilt

Status: permanent. Parts of the original that the port leaves out.
Module: gundll.dll (`src/gundll/GunUnused.cpp`, `GunHost.cpp`, `GunBrowser.cpp`, `GunMessages.cpp`, `GunMessageFactory.cpp`, `GunNetClient.cpp`).

**Retail.** The library is the client of a whole service. Besides the connection, the host registration and the server list it has interfaces for an HTTP request (`0x10002bb0`), accounts (`0x100030f0..0x100036df`), chat rooms (`0x100036e0..0x1000416f`), friends (`0x10004170..0x1000478f`) and row helpers (`0x10006e40..0x10006e7f`), nine further host methods, three further server list requests, 179 message classes of which the factory (`0x10008f80`) builds 174 from received text, and DirectPlay server and peer transports.
**Port.** The COM surface is the original's: `QueryInterface` hands out all eight interfaces, every vtable has the original's slots, every slot pops the original's number of bytes and makes the original's `this` adjustment. Not rebuilt, and answering with `E_NOTIMPL` (`0x80004001`) after the precondition checks the original makes first (not initialised, not connected, no session, a null argument):
- every method of the HTTP, account, chat, friends and row helper interfaces;
- `IGunHost` `DestroySession`, `AddPlayer`, `RemovePlayer`, `GetPlayerCount`, `EnumPlayers`, `GetProperty`, `DeleteProperty`, `GetPropertyCount`, `EnumProperties`;
- `IGunBrowser` `RequestViewList`, `RequestHeaderRow`, `RequestRowPage`;
- inside the transport, the DirectPlay client's host enumeration and connection information and the endpoint's record append, which nothing in the library calls.

The DirectPlay server and peer transports, the host glue, the asynchronous connect and the WinINet code are not built.

Received messages: the classes on the game's paths are rebuilt (Connect, ConInfo, ConnectRes, ConInfoRes, HostData, HostDataRes, Page, PageRes, and the local events ConnectEv, DisconnectEv, ConnectFailedEv). Every other type the original's factory builds becomes a generic message: the same type code, the ready flag set, the parsed document, and the header the original's base class reads (none, Cx, or Cx and HR, with the same rules); the object is 0x3c bytes, everything behind the header is zero. A caller can tell the difference in three ways: the fields behind the header read zero; a message whose class in retail refuses it for a missing or malformed field is delivered with its header; serialising it writes only `<Element header />`. The class-specific parsing does not run: a received MHostData (`0xC100`) no longer initialises the shared record pool, and DsRegisterServer and DsAddServerEv (`0xA104`, `0xA300`) do not call `CLSIDFromString`.
**Why.** The game obtains `IGunConnection`, `IGunHost` and `IGunBrowser` only (DALib, `FLServer.exe` and `freelancer.exe` hold no other interface id) and calls `Initialize`, `Connect`, `Disconnect`, `GetStatus`, `GetLastError`, `DispatchQueue`, `CreateSession`, `SetProperty` and `RequestPage`. Its two readers read at most the type code of a message of another type: DALib's `CGunWrapper::Read` (`0x065c5b30`) returns 0 at once, and `CLoginMgr::Read` (`0x005ab590`) acts on PageRes (`0x7204`) only. A stock game cannot notice. The module page is [re/gundll.md](re/gundll.md).

## The retail packet format

The packet format is not a deviation. The port stays compatible with retail servers and clients, so every asymmetry of the wire format is kept. The quirks are listed in [re/packet_format_quirks.md](re/packet_format_quirks.md), ordered by channel and packet type.
