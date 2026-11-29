# Deviations from retail

This file lists the places where the port knowingly does something other than the retail game. Comments in `src/` refer to the entries by their heading. Read it together with [substitutions.md](substitutions.md), which explains the term "substitution".

The entries come in four groups, in this order:

1. Features that exist only in the port.
2. Changes needed to run on current Windows.
3. Safety fixes. Retail reads memory it never wrote, or overruns a buffer, so its behaviour is undefined. The port behaves in a defined way.
4. Places where the port gives the same behaviour from different source code.

Every entry is permanent.

Not recorded here:

- Bugs of retail that the port reproduces on purpose. They are in [retail_bugs_kept.md](retail_bugs_kept.md).
- Quirks of the retail packet format that the port keeps so that it stays compatible with retail servers and clients. They are in [re/packet_format_quirks.md](re/packet_format_quirks.md).
- Differences that follow from the rule "no retail ABI": modern `std::` containers instead of VC6 nodes, and different struct sizes.

An entry says what retail does (with the address in the retail program file), what the port does (with the file in `src/`), and why. Its `Status:` line gives the group.

Defects of retail that the port corrects are listed in [retail_bugs_fixed.md](retail_bugs_fixed.md). Most of those fixes change nothing with the stock game data. The few that do are named on that page. Examples: a fleeing trader far from its lane ring now runs towards the ring, a stale list highlight is cleared, and the nav map shows every member of a group of three or more. Fixes that change how the stock game looks or plays are optional there: they are off unless a define is set.

## Port-only features

### Client: widescreen resolutions, Hor+ cameras (WIDESCREEN)

Status: permanent. Port-only feature, with no build switch.
Module: freelancer.exe / Client.

Retail only knows 4:3:

- The settings page holds five fixed resolutions (constructor `0x004a982f..0x004a98bc`).
- It accepts a device mode only when `Width * 3 == Height * 4` (`FUN_004af120`).
- Cameras store a horizontal half-angle and derive the vertical one from the viewport aspect (`FUN_0040fd60`, `FUN_0040f8c0`, `FUN_00556ce0`, `FUN_0041a140`).

On a wide screen the picture therefore loses its top and bottom, and the Win3D interface (camera `DAT_0067dbf8`) is cropped.

The port does this:

- Hor+ cameras. The stored horizontal half-angle means the angle at 4:3 of the same height. A camera whose viewport covers the whole surface width widens the tangent by `surface aspect / (4/3)` (`src/freelancer/Client/Core/widescreen.h`). The inverse conversions divide by the same factor. HUD window viewports (target, comm, nav map, preview) are not wider than the surface and stay on the retail maths. The letterbox keeps the full width and cuts only the height. At an aspect wider than 1.85 the bars do not go negative.
- The interface stays 4:3 in the centre, scaled by height. Code that tied its scale to the surface width takes `WidescreenEquivalentSurfaceWidth` instead. This covers font selection (`FUN_00416110`, `FUN_00416f50` and their cache key), the HUD bands (`FUN_004d5410`), contact captions, the steering circle, lead markers, the ticker, the nav map and the cursor. The loading picture is drawn 4:3 in the centre.
- The mode list of the settings page is built from the device modes. A mode must be at least 800×600 and at least as wide as 4:3. The list holds up to 24 resolutions (16 and 32 bit). The selection is keyed by width only, and one height remains per width: the one whose aspect is closest to the desktop. Without a saved `[Display] size`, a fullscreen start uses the desktop resolution.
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
**Port.** The mutex is created at the same place, unconditionally. When it already exists (or the handle is null), the port does not exit there. It remembers this and decides right after `g_display.LoadStartupConfig`, before `ErrorHandler::activate` opens the logs. The decision uses the port-only key `allow_multiple_instances` in `[Developer]` of freelancer.ini (`bin/freelancer.ini` carries it commented out). If the key is missing or false, the client leaves `WinMain` with 1, as in retail. If it is true, the client carries on. A refused second client therefore exits a little later than in retail: after the EULA check, `CoInitialize`, the `atexit` registration of the teardown and the load of `resources.dll`, but before any window or log exists. The exit goes through `ClientAtExitTeardown`, like the other exits after that point.
**Why.** To test multiplayer by running several local clients against one FLServer. The ini path is not known yet at the point where retail tests the mutex.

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
Module: DALib (`src/DALib/CDPClient.cpp`, `DPN_MSGID_ENUM_HOSTS_RESPONSE` case of the message handler, ~line 384).

**Retail.** `EnumerateHosts` (.text:065c2870) builds a TCP/IP host address with no hostname and calls `IDirectPlay8Client::EnumHosts`. The handler queues every `ENUM_HOSTS_RESPONSE`. DirectPlay 8.1 was IPv4-only, so every sender was IPv4. The client stores the sender's `hostname` and parses it with `inet_addr` (`CLoginMgr`, 005acea9..005acf78). `FRemoteServerImpl::Connect` rebuilds `x-directplay:/hostname=<host>;port=<n>`.
**Port.** The handler reads the sender's `hostname` and does not queue an answer whose host contains `:` (`wcschr(SenderHost, L':')`). The current dpnet.dll enumerates over IPv4 and IPv6. A link-local `fe80::…` sender (no scope id) breaks `inet_addr` and Connect. The IPv4 answer of the same host arrives on the next retry.
**Why.** An explicit IPv4 broadcast hostname on the enumeration address did not stop the IPv6 answers. The port drops them in its own handler, which does not depend on the system.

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

### rpclocal / Server / Content: indeterminate stack bytes are written as zeros

Status: permanent safety fix. Retail passes on bytes it never wrote (stack and heap garbage). The port writes zeros.

**Retail.** Local structures on the stack or heap do not write some of their bytes (padding, upper halves of words, field tails). The "value" then goes to the wire or to the receiver as garbage. For example, `HandlePacket` has a frame without initialisation (`SUB ESP,0x214` at `06d81185`), and the packet constructors do not touch the payload.
**Port.** It writes 0. Retail's value is undefined, so it cannot be reproduced.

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

Known places in Server.dll:

- `EQInfo` in `pub::SpaceObj::Dock` and `SetDockEquipment` (`src/Server/Space/server_pubspace.cpp`, `src/Content/SpaceSupport/DockQueues.cpp`). Retail writes the dword `+0` and the byte `+4`.
- `PhySys::CreateParms` in `JumpIn`, `Relocate` and `Launch` (`Name[1..7]`, `Pad27`; `SpaceObj_InitTransferParms`).
- `FInvincibility` in `SetInvincible` and the `SPRequestInvincibility` record (padding `+6/+7`, `server_iservers.cpp`).
- `payload+4` in `IServerImpl::CommComplete` when both ids fail to resolve.
- `PhantomParms +0x07..0x0f` in `Phantom::Create`.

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

Retail keeps the sound archetype map in a red-black tree (`+0xF8`). The port uses an array sorted by id: insertion adds ascending ids and removal shifts the rest. The traversal order and the result of any lookup therefore match the tree. For example, `FSoundManager::DestroyAllArchetypes` (`src/SoundManager/SoundManager.cpp:1821`, = `FUN_06ee4800`) destroys the archetypes in ascending id order. Only the representation differs.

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
Code: `src/include/x87_trig.h` (`X87Sin`, `X87Cos`, `X87Tan`, `X87Atan`, `X87Atan2` and the `...F` variants), `src/IVP/ivp_physics/ivp_environment.cpp` (`IVP_Sim_Unit_Manager::simulate_variable_time_step`).

**Retail.** `FUN_06360a40` sets the x87 precision control to a 64-bit significand for the whole simulation step. Retail inlines `FSIN`, `FCOS`, `FPTAN` and `FPATAN` at each call site. An intermediate value that feeds the instruction stays in an x87 register at 64 bits.
**Port.** The helpers execute the same instruction and round the result once, to the width retail stores it at. Their argument is a `double`, though. A value that retail keeps in a register at 64 bits reaches the instruction rounded to 53 bits, because the compiler has no 80-bit type. An angle that comes out of a trigonometric call inside the step can therefore differ from retail's in the last bits (up to about 11 bits of retail's 64-bit significand are not in the argument). Outside the step, the precision control rounds such values to 24 or 53 bits, and a `double` holds them exactly. No visible effect is known. A physics run does not reproduce retail's values bit for bit.
**Why.** Holding the values at 64 bits would need 80-bit arithmetic in the source, which the compiler does not offer.

### Star lens flare: bead and spine vectors grow in other steps than retail's, the bead draw order follows heap addresses

Status: permanent. Same behaviour, different source. The draw order of the beads can differ from retail's for the same star.
Code: `src/freelancer/Client/Space/Environment/star_sphere.cpp` (`FlarePushBead`, `SpinesPushElem`, `FStarFxChild40::LensFlareLoadFromIni`).

**Retail.** The bead pointer vector (`FUN_00537260`) and the spine record vector (`FUN_005126f0`) grow like the VC6 vector: the new capacity is the size plus the larger of the size and one (1, 2, 4, ...). Each bead is a separate heap block. After loading, the bead pointer list is sorted by pointer value (`FUN_00512b00`), so the beads are drawn in the order of their heap addresses.
**Port.** The vectors start at a capacity of four and double, with hand-written copy loops. Each bead is still a separate heap block, and the list is sorted by pointer value as in retail. The heap calls in between differ from retail's, though, so the allocator can place the blocks in another order. The beads of a star can then be drawn in a different order than in retail. They are additive highlights, so the difference is a barely visible change in the image where they overlap.
**Why.** The order follows from the state of the allocator, which the port cannot reproduce.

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

## The retail packet format

The packet format is not a deviation. The port stays compatible with retail servers and clients, so every asymmetry of the wire format is kept. The quirks are listed in [re/packet_format_quirks.md](re/packet_format_quirks.md), ordered by channel and packet type.
