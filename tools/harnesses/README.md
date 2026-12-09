# In-Game Test Harnesses (`tools/harnesses/`)

## `fl_probe`: In-Game DACOM `[Libraries]` Probe

`fl_probe` is a standalone 32-bit x86 Windows DLL and Python scenario runner that exercises the compiled Freelancer runtime (`freelancer.exe` + `DATA/`) end-to-end without modifying `src/`, `bin/`, or `DATA/`.

### How It Works

1. **Isolated Staging (`tools/harnesses/.staging/`)**:
   - `runner.py` creates an isolated runtime layout under `tools/harnesses/.staging/`:
     - `DATA` directory junction pointing to `<repo_root>/DATA`
     - `EBUEula.dll`, `EULA.RTF`, and `EXE/gundll.dll` copied from the repo root / `EXE/`
     - Runtime executables, DLLs, PDBs, and config templates copied from `bin/` alongside the compiled `fl_probe.dll`
   - Staged `DACOM.INI` (the game's) and `dacomsrv.ini` (FLServer's) add `LOCKABLE_BACKBUFFER = true` under `[RenderPipeline]` and append `fl_probe.dll` to `[Libraries]`.
   - Staged `freelancer.ini` disables `[Startup]` `movie_file` playback, enables `[Developer] run_when_inactive = true` so background windowed frames render, reduces `[ListServer]` to `hostname = 127.0.0.1` and `port = 2300` (the template's commented lines name outside list servers and are dropped), and optionally injects `[Login]` (`name = SinglePlayer`, `char = <name>`) to boot straight into a saved game.
   - Before a game process starts, the runner checks every staged `.ini` and `.cfg` file (and the generated `FLServer.cfg`) for anything that can name a host other than loopback and this machine's own addresses (read with `GetAdaptersAddresses`, as the network guard does): IPv4 literals, the values of host-like keys (`hostname`, `host`, `server`, `address`, `url`, `ip`; commented lines included), domain names and URLs. A finding stops the run before anything starts. `flconfigdatabase.txt` (display driver versions) is not part of the check.

2. **DACOM Factory & `IRenderPipeline` Vtable Hooking (`fl_probe.cpp`)**:
   - On `DLL_PROCESS_ATTACH`, `fl_probe.dll` reads its scenario path (`FL_PROBE_SCENARIO`), log output path (`FL_PROBE_LOG`), and screenshot directory (`FL_PROBE_OUT_DIR`).
   - It resolves `DACOM_Acquire` from `dacom.dll`, retrieves the `DirectX9` factory registered by `RP9.dll`, and registers a wrapper `IComponentFactory` for `"DirectX9"` at higher priority (`0x50000000`).
   - When `SystemContainer` instantiates `DirectX9`, the wrapper delegates to the original factory and patches the `IRenderPipeline` vtable:
     - `CreateBuffers` (slot 12): captures the main `HWND` and starts the watchdog timer thread (`max_seconds`).
     - `SetPerspective` (slot 37): tracks when 3D scene geometry is being drawn (distinguishing live 3D scenes from 2D splash and loading frames).
     - `BeginScene` / `EndScene` / `ResetRenderStatesToDefaults` / `SetRenderState` (slots 57, 58, 59, 60): enforces `D3DRS_FILLMODE` (`D3DFILL_SOLID = 3` or `D3DFILL_WIREFRAME = 2`) across every draw batch in the frame.
     - `SwapBuffers` (slot 16): drives the scenario step state machine, captures the back buffer via `LockBuffer` (slot 17) + `UnlockBuffer` (slot 18) before presentation, converts pixels with opaque alpha (`0xFF`), encodes PNG files via Windows Imaging Component (`IWICImagingFactory`), and writes pixel statistics to the JSONL event log.
   - Before `RP9.dll` calls `Direct3DCreate9`, the probe picks the render device and logs it as the `render_device` event (`mode`, `legacy_adapters`, `legacy_caps_hr`, `d3d9ex_hr`, `d3d9ex_adapters`). The choice is automatic:
     - `d3d9`: legacy `Direct3DCreate9` has a HAL adapter (interactive desktop, connected remote session). `RP9.dll` runs unmodified.
     - `d3d9ex`: legacy D3D9 reports no HAL device but `Direct3DCreate9Ex` has an adapter. An IAT wrapper on `RP9.dll` returns the D3D9Ex object, translates `D3DPOOL_MANAGED` textures to `D3DUSAGE_DYNAMIC | D3DPOOL_DEFAULT`, and logs the `CreateDevice` result (`d3d9ex_create_device`).
     - `null`: no D3D9 adapter at all. A disconnected remote session has no display output; legacy `Direct3DCreate9` then lists 0 adapters (`GetDeviceCaps` returns `D3DERR_INVALIDCALL`), `Direct3DCreate9Ex` and `Direct3DCreate9On12` (also with a WARP D3D12 device) fail or list 0 adapters, while DXGI still lists the GPUs as render-only adapters. `Direct3DCreate9` then returns the null device of `null_d3d9.h`: one adapter, plausible caps and display modes, resources in system memory, `Present` paced to 60 Hz, nothing drawn. The game, its server and its missions run; `screenshot`, `frame_dissect` and `video_start` steps log `ok: false` with `error: no_display_adapter` instead of capturing.
   - `SwapBuffers` results other than `GR_OK` are logged as `swap_result` events when they change; a positive result (`S_PRESENT_OCCLUDED`) is passed on as `GR_OK`.

3. **In-Process Virtual Input Injection**:
   - Enabled automatically whenever a scenario contains input steps (or via `[probe] virtual_input = true`), without touching host OS cursor position or physical keyboard state, and working identically on unfocused windows or non-interactive desktops.
   - Patches `DINPUT8.dll!DirectInput8Create` to serve an in-memory `IDirectInput8A` / `IDirectInputDevice8A` (`GUID_SysMouse`) providing buffered button transitions (`GetDeviceData`) and immediate button/axis state (`GetDeviceState`), avoiding exclusive hardware acquisition.
   - Patches `USER32.dll` input/focus APIs (`GetForegroundWindow`, `GetFocus`, `GetActiveWindow`, `GetCursorPos`, `SetCursorPos`, `ShowCursor`, `GetKeyState`, `GetAsyncKeyState`) across `freelancer.exe`, `imeui.dll`, and `Common.dll`, plus subclasses the main window `WndProc` to shield against external `WM_ACTIVATEAPP(FALSE)` and `WM_KILLFOCUS`.
   - Synthesizes `WM_KEYDOWN`/`WM_KEYUP` (preserving scan codes and repeat/transition bits) and `WM_MOUSEMOVE` messages directly to the game window.
   - Interface controls (navigation bar, dealer windows, dialogs) are found in the game's own data, and every click is checked against the game's own hover. The interface is a tree of Win3D objects in a 3D interface scene. Win3D keeps every object in a registry list (`g_Registry`, Win3D.cpp: a count and a chain of nodes whose payload is the `CWin3D`), which `Win3DPick` walks; on every mouse move the game builds the cursor ray, picks the object under the cursor and keeps it in its hover (`g_Hover`). The probe reads both (data only): for each object the Win3D name, the RTTI class name, the names of its ancestors, the `CWinControl` user data (the navigation bar tabs keep their tooltip ids there), the flags (active, visible, pickable) and the position (`Placement.translation`). The addresses of `g_Hover`, `g_Registry` and the interface camera `g_Win3DSceneCamera`, and the member offsets (`CWin3D` name, parent, flags and placement, `CWinControl::m_UserData`, the `CSpaceCamera` members of the screen mapping) come from the staged `freelancer.pdb` (logged once as `win3d_access`, with `direct_lookup` telling whether the registry path is available); the class name comes from the object's RTTI. The game's own functions are not called: link-time code generation gives them a register calling convention that differs between builds.
   - Screen point of an object: the cursor ray is the camera rotation times `CSpaceCamera::ScreenToNearPlane`'s point, so an object whose position in camera axes is `p` lies under `(ScreenCenterX + XScale * p.x / -p.z, ScreenCenterY + YScale * p.y / -p.z)`. The position is the middle of the object's hit shape: for a text window (`CTextWin`, such as the main menu buttons) `Placement.translation` is the top-left corner of a `m_Width` × `m_Height` rectangle, for a rich text window (`CBaseRichTextWin`, such as the menu pages' buttons and tables) of the rectangle `m_WorldRect`; for another `CWinControl` the hit box sits at `Placement.translation` + `Offset` + `m_HitOffset` (`CWinControl::HitTest`; `CWinControl::SetPosition` gives the children of a bar the bar's translation, and the offset places each button); for any other object it is `Placement.translation`. When the point lies outside the step's region (the middle of a whole table, of which the region picks a row), the probe uses the region's centre instead.
   - `mouse_click` with a control selector finds a click point, then clicks through the normal input path (game cursor, move, button press and release). With `control_lookup = fast` (default):
     - direct: the first registry object that matches the selector, is active, pickable and visible with every ancestor visible, and whose screen point lies in the step's region (without one, the first at most 64 pixels outside it, else the first that matches). The mouse goes to its point; two frames later the game's hover must be that object, and the press follows;
     - spiral: when the hover is another object (the origin outside the object's hit shape, or another control on top), points on square rings 8, 16, ... 48 pixels around it, one per frame, up to the first point whose hover is the object;
     - scan: when the spiral fails, a grid over the region with four times the step's `grid` spacing, then one with the step's spacing, one point per frame, up to the first point whose hover is a control that matches the selector.
     A control that is not in the registry (not there yet, or not active) is looked up again every 2 frames until the step's `timeout` (default 30 s); after 5 s every 16th of these lookups also scans the region, in case registry and hover disagree. The game picks its hover object on mouse moves only, so a check repeated at the point the mouse is already at goes one pixel aside; a direct point with no object under it at all (a page still fading in) is checked again up to 15 times before the spiral. Without registry access (a symbol missing from the PDB) a point remembered from an earlier click with the same selector is checked first (`remembered`), then the region is scanned; a repeated lookup then scans with the step's spacing only every fourth time. A failed hover check on the first lookup is logged as `control_check_failed`. With `control_lookup = full` only the scan at the step's spacing runs, and every lookup frame is paced like the rest of the run. The control is logged as `control_target` with its `method` (`direct`, `spiral`, `remembered`, `scan`, `scan_full`) and the number of lookups; `mouse_click` logs `step_frames` and `step_ms` (frames and real milliseconds from the start of the step to the release). When the time limit passes without the control, `control_not_found` is logged, the runner fails the run, and the scenario ends there (`on_failure = quit`, default) or goes on without the click (`on_failure = continue`).
   - In fast mode the frames of a lookup are not held to real time (`virtual_clock_pace = realtime`); the virtual clock advances by one step per frame as always, and pacing resumes from the frame after the lookup.
   - `wait_control` waits for a control without clicking it: present (in the registry, active and visible with every ancestor visible) or absent, the registry read every frame; without registry access lookups as above decide.
   - `dump_controls` logs every registry object as a `control` event (name, class, parent, user data, flags, `shown`, screen point in pixels and normalized), after a `dump_controls` event with the number of shown objects and the camera values, which is how the names for a selector are found. Without registry access it sweeps the region and logs every object hit, with the middle of its hit extent.

4. **Media Foundation MP4 Video Capture**:
   - Captures pre-present back buffers via `LockBuffer`/`UnlockBuffer` directly in `SwapBuffers`, bilinear-downscales BGRA frames to preserve thin wireframe geometry, and encodes H.264 `.mp4` natively via Windows Media Foundation `IMFSinkWriter` (`MFVideoFormat_RGB32` with explicit positive `MF_MT_DEFAULT_STRIDE` for top-down orientation).
   - Frame capture pacing targets `[probe] video_fps` using `QueryPerformanceCounter` timestamps so variable engine framerates play back at real-time speed, and active recordings finalize automatically if `quit` or watchdog shutdown triggers.

5. **Game-Event Trace (Content.dll)**:
   - Content.dll is loaded by Server.dll after the probe attaches, and a loaded save can start its story mission within the same frame. The probe therefore hooks `LoadLibraryA` and `LoadLibraryExA` in every module of the game folder and patches Content.dll's import table as soon as it is loaded; `SwapBuffers` repeats the check every frame. The hooks call the original Server.dll functions.
   - Hooked imports from `Server.dll`, each written to the probe log as one event with the frame number:
     - `pub::Controller::_SendMessage`: event named after the message (`guide_not_followed`, `lead_object`, `tether_object`, `player_mission_changed`, `mission_start`, ...; `controller_message` for ids outside 0x1000..0x1011), with `controller` and `msg`. Decoded payloads: `guide_not_followed` has `ship_id`, `no_fail`, `fail_text_id`, `fail_text_id_hex`; `lead_object` has `ship_id`, `watched_id`, `progress`, `value`; `tether_object` has `ship_id`, `watched_id`, `released`; `player_mission_changed` has `mission_controller`, `player_id`.
     - `pub::Player::DisplayMissionMessage`: event `mission_message` with `type` (`failure`, `success`, `objective`, `history`, ...), `type_id`, `text_id` / `text_id_hex` (the mad-lib id of the FmtStr, i.e. the displayed text id), `has_values`, `broadcast`.
     - `pub::SpaceObj::SendComm`: event `send_comm` with `sender`, `target`, `voice`, `line_count`, `first_line`, `duration`.
     - `pub::AI::SubmitDirective`: event `submit_directive` with `ship_id`, `op_type`, `priority`, `result`; a goto op (`op_type` 3) adds `goto_kind`, `dest`, `max_speed`, `tether_object`, `tether_near`, `tether_far`.
     - `pub::SetTimer`: event `set_timer` with `controller`, `timer_id`, `user_data`, `timeout` (the gameplay trace leaves out `user_data`, which is often a heap address).
   - The `content_hooks` event records the Content.dll base address and which of the five imports were patched.
   - `npc_ship_created` also logs `ship_id`. With `[probe] trace_positions` set, a `positions` event lists the player ship and the ships named in `submit_directive` with their positions; with `trace_npc_comm` also set, it adds `npc_comm` with `muted` and `lines_left` of each `CContentNpcShip` announced by `npc_ship_created`.
   - Every traced event increments a counter under its event name; `mission_message` also counts under `mission_message.<type>`. The `wait_event` step waits on these counters.

6. **Repeatable Runs (`virtual_clock`, `seed`)**:
   - Two runs of the same binaries differ because of the clocks and the random seeds: the frame time comes from `QueryPerformanceCounter` (`Timing::Delta` in Common.dll, checked against `GetTickCount`), so wall-clock jitter changes every frame's dt and with it every trajectory; scenario steps given in seconds start on different frames; `srand(timeGetTime())` in `freelancer.exe` (EngineInit) and `Server.dll` (`IServerImpl::Startup`) seeds the one `rand` state the game thread shares with Content.dll (random population, voice line picks).
   - With `[probe] virtual_clock = <fps>`, every module of the game folder (all of the staged `bin/` except `fl_probe.dll`, including modules loaded later) reads `QueryPerformanceCounter`, `GetTickCount` and `timeGetTime` from one virtual clock. It advances by `1 / fps` seconds per `SwapBuffers` call and, when the game thread calls `Sleep`, by the requested time; it stands still otherwise, so every frame lasts exactly one step and a loading pause lasts none. `QueryPerformanceCounter` and `GetTickCount` come from the same tick count, so `Timing::Delta`'s 50 ms cross-check never falls back. The clock starts at fixed values (8,000,000 s of counter time, tick count `0x40000000`) far above a real reading, so a `Timing::Delta` started before its module was patched never sees time run backwards.
   - The step machine (`seconds`, `timeout`, `trace_positions`, `trace_interval`) and the DirectInput timestamps use the virtual clock too.
   - `virtual_clock_pace = realtime` (default) holds each frame until real time has caught up with the virtual time, so the game runs at the same speed as with the real clock; `none` runs frames as fast as the game can render them: the null render device stops pacing `Present`, and on a D3D9 display the device is created and reset with `D3DPRESENT_INTERVAL_IMMEDIATE` instead of RP9's `D3DPRESENT_INTERVAL_ONE`, so `Present` does not wait for the vertical blank (logged as `present_immediately` in `render_device`). Audio and anything else outside the game thread still run in real time.
   - `seed = <n>` passes `n` to `srand` in `freelancer.exe` and `Server.dll` (default `1` with the virtual clock; `seed = off` keeps the game's own seed, which the virtual `timeGetTime` already makes constant). Content.dll's `srand` (random missions seed from their saved seed) is not touched. Each call is logged as `srand` with `module`, `requested` and `applied`.
   - The `virtual_clock` log event records `enabled`, `fps`, `step_ticks`, `qpc_frequency`, `paced`, `seed_fixed` and `seed`.
   - What stays outside the clock: threads other than the game thread (sound streaming, DirectSound), comm line ends when a sound device plays the voice (`CommChannel` waits for the voice to finish; without a sound device lines end by the frame-counted timers), the real-time watchdog (`max_seconds`), and heap addresses (pointer values are left out of the trace).

7. **Gameplay Trace (`trace = true`)**:
   - A per-run JSONL file (`.out/<scenario>/<scenario>[.<label>].trace.jsonl`, path in `FL_PROBE_TRACE`). Every line is `{"f": <frame>, "t": <game clock seconds>, "event": <kind>, ...}`; `f` counts `SwapBuffers` calls since the probe attached, `t` is the virtual time with the virtual clock and the real time otherwise.
   - Values come from Server.dll exports only (`pub::Player::GetShip`, `GetSystem`, `GetBase`, `InspectCash`, `EnumerateCargo`; `pub::System::ScanObjects`; `pub::SpaceObj::GetLocation`, `GetMotion`, `GetHealth`, `GetShieldHealth`, `GetTarget`, `GetType`), so the trace needs no member offsets and works for any build. Single player has one client, player id 1.
   - Events:
     - `trace_start`: `virtual_clock`, `seed`, `interval`, `radius`.
     - `step`: `step`, `action` when a scenario step starts.
     - `srand`: `module`, `seed`.
     - `player` (on change): `ship`, `system`, `base` (0 while undocked / without ship).
     - `money` (on change): `value`. `cargo` (on change): `items`, a sorted list of `[good id, count]`.
     - `spawn`: a ship that is new in the player's system, with `id`, `type` (object type bits), `pos`, `hull`, `target`. `despawn`: a ship that has left the system list (destroyed, docked, jumped or removed by the population manager), with `id` and `last_hull`.
     - `target` (on change): `id`, `target` for every ship of the system, the player's included.
     - `state` every `trace_interval` game seconds: `rand` (number of `rand` calls in all game modules so far) and `objs`, the player's ship and every ship within `trace_radius` metres of it (negative radius: every ship of the system), each with `id`, `pos` (metres, 2 decimals), `rot` (Euler angles in degrees in the order of a save's `rotate`), `vel` (m/s), `hull`, `shield` (`-1` without a shield) and `shield_up`.
     - The Content.dll events of section 5 (`submit_directive`, `send_comm`, `mission_message`, controller messages, `set_timer` without `user_data`), `positions` (with `trace_positions`) and `first_3d_scene_frame`.
   - A fault inside a Server.dll call stops the trace; it ends with a `trace_fault` line.
   - The trace also writes log events that count as game events for `wait_event` and `[expect]`: `docked` (the player is in a base after being in space), `launched` (in space after being in a base), `entered_base` and `entered_space` (the first place of the run, after a save or character load), each with `ship`, `system`, `base`; `money_changed` (`value`, `delta`) and `cargo_changed` (`items`, the number of entries) on every change after the first sample; `despawn` (`id`, `last_hull`). On a dock the ship id becomes 0 a few frames before the base id is set; `docked` follows the base id.
   - `trace_npc_comm = pdb` reads the offsets of `CContentNpcShip::m_CommMuted` and `m_CommLinesLeft` from the `Content.pdb` next to the loaded `Content.dll` (DbgHelp type information, base classes included) and logs them as `npc_comm_offsets`; two builds with different layouts can then both be traced. `trace_npc_comm = <muted>, <lines>` still takes fixed offsets.

8. **Fault Log and Heap Checks (`fault_log`, `heap_check`)**:
   - `fault_log = true` installs a vectored exception handler for fatal exceptions (heap corruption `0xC0000374`, access violation, stack buffer overrun, illegal or privileged instruction, integer division by zero, stack overflow; at most four per run). It runs while the heap may already be damaged, so it first writes, from stack buffers only, a `fault` event (code, `module+offset` of the faulting address, thread, frame, whether the quit was already posted; for an access violation the access kind and target) and a `fault_stack_scan` event (return addresses into the game's modules found between ESP and ESP + 8 KB). Then it walks the stack with DbgHelp (`StackWalk64`, symbols and lines from the staged PDBs) and writes one `fault_frame` event per frame with `module+offset`, function and `src/...` source line. The exception is passed on, so the process ends as it would without the handler.
   - `heap_check = <frames>` runs `HeapValidate` on every heap of the process every that many frames and once when the quit is posted (`heap_check_quit`). The first failure is logged as `heap_check` with the frame, the last frame that passed and whether the failing heap is the process heap. `HeapValidate` does not see every damaged block (a block whose contents but not its header were overwritten); a corruption found only when the block is freed shows up in the fault log instead.

9. **Modal Dialogs**:
   - A message box blocks the game thread until it is answered. The probe patches `MessageBoxA` / `MessageBoxW` in `freelancer.exe`, `Common.dll` and `dacom.dll` and `DialogBoxParamA` (low-machine warning, template `0x82`) in `freelancer.exe`, answers them itself and logs a `message_box` event with `caption`, `text`, `type` and `answer`.
   - Answers: Yes for Yes/No boxes (the critical warning "continue without sound?", which DALib raises when DirectSound has no device, as in a disconnected session), Ignore for Abort/Retry/Ignore (asserts), Cancel for Retry/Cancel, OK otherwise; 1 (continue) for the low-machine warning. A fatal error box is answered with OK and the game exits with code 1.
   - The runner lists the answered boxes when the game exits with a non-zero code or is killed, and on a hard timeout also the game's visible windows with their texts.

10. **Clean Exit & Profile Safety**:
   - On completion (`action = quit`) or `max_seconds` timeout, `fl_probe.dll` clears virtual input state, finalizes any open video writer, and posts `WM_CLOSE` to the game window so `WinMain` tears down cleanly and returns `0`.
   - Any staged `.fl` save file under `<CSIDL_PERSONAL>/My Games/Freelancer/Accts/SinglePlayer/` uses a dedicated `fl_probe_*` filename and is removed in a `finally:` block, alongside restoring `PerfOptions.ini` and `AutoSave.fl`.

11. **Network Guard**:
   - Every process the probe is loaded into (game, FLServer, `net_guard_test.exe`) gets the guard in `DLL_PROCESS_ATTACH`, before any other hook: it refuses every network operation whose destination is neither loopback (`127.0.0.0/8`, `::1`) nor one of this machine's own unicast addresses. The game's multiplayer menu and DirectPlay's helpers reach for outside hosts (list server, LAN enumeration, UPnP discovery at the router); the guard keeps all of it on the machine.
   - The own addresses and names are read once when the guard is installed (`GetAdaptersAddresses` without anycast, multicast and DNS server entries; `GetComputerNameEx` for the DNS host name, the fully qualified name and the NetBIOS name) and logged as `net_local_addresses` (`ipv4`, `ipv6`, `names`). Destinations are compared with them exactly, so the broadcast address of a subnet is not among them.
   - The hooks sit in the function bodies of `ws2_32.dll`, not in import tables, so they apply to every caller: the game modules, `dpnet.dll` (DirectPlay), its NAT helper `dpnathlp.dll`, `wsock32.dll` (whose `connect`, `sendto`, `bind`, `gethostbyname` and the other socket functions forward to `ws2_32.dll`) and modules loaded later. A function that starts with the hot-patch prologue (`mov edi, edi` after five bytes of padding) gets a long jump in the padding and a short jump over the prologue; any other function gets a trampoline: its first whole instructions (relative calls and jumps relocated) are copied into an executable block of the probe, followed by a jump back. 24 functions: `connect`, `WSAConnect`, `WSAConnectByNameA/W`, `WSAConnectByList`, `WSAJoinLeaf`, `sendto`, `WSASendTo`, `WSASendMsg`, `WSAIoctl` (the `ConnectEx` and `WSASendMsg` extension pointers it returns are wrapped too), `setsockopt` (multicast joins), `bind`, `gethostbyname`, `gethostbyaddr`, `getaddrinfo`, `GetAddrInfoW`, `GetAddrInfoExA/W`, `WSAAsyncGetHostByName/Addr`, `getnameinfo`, `GetNameInfoW`, `WSALookupServiceBeginA/W`. The `net_guard` event lists each with the method and its first bytes; when one of them cannot be hooked, the probe ends the process with exit code `0x4E47` before the game runs, and the runner reports it.
   - Rules: a connect or send to any other IPv4 or IPv6 address fails with `WSAEACCES`, broadcast (`255.255.255.255` and the subnets' broadcast addresses) and multicast included; a multicast join fails the same way; a name lookup fails with `WSAHOST_NOT_FOUND` for every name except `localhost`, this machine's own names (Windows answers them from its own address list) and literals of allowed addresses; a reverse lookup of an address other than loopback fails; `bind` to the wildcard address or to an address that is neither loopback nor this machine's own binds to `127.0.0.1` or `::1` instead (logged as `net_bind` with the bind's `error`). A bind to an own address stays, so a socket bound there can receive from the network; every answer to another host is refused. The firewall can then ask about the program (see section 12).
   - Each refused attempt is counted per function, destination and calling module; the first five of each are logged as `net_blocked` with `api`, `kind`, `dest` and `caller`. The first use of each allowed pair of socket address and destination is logged as `net_allowed` (`api`, `from`, `dest`, `caller`). `net_guard_summary` at exit holds the totals, the refused attempts per destination (`destinations`) and the allowed pairs with their count and the times of their first and last use (`allowed_pairs`).
   - The runner fails a run whose guard is not installed, and a run with a refused attempt that no `net_blocked.allow` pattern of `[expect]` names: `net_blocked.allow = <pattern>, <pattern>` (repeatable), where `*` stands for any text and `?` for one character. The run summary ends with `net_blocked: <n>` and one line per destination, marked `expected` or `not expected`.
   - `python -m tools.harnesses.fl_probe net-guard-test` proves the guard without the game: it builds `net_guard_test.exe` (`net_guard_test.cpp`), which loads `fl_probe.dll`, checks that all 24 functions jump into it (and stops without a network call otherwise), then tries every refused case against the documentation address `192.0.2.1`, `[2001:db8::1]` and the name `fl-probe-test.invalid`: lookups through all lookup functions, `connect`, `sendto` and their variants, `ConnectEx` and `WSASendMsg` through their extension pointers, broadcast to `255.255.255.255`, a multicast join and send, the `wsock32.dll` functions, and DirectPlay `EnumHosts` to `192.0.2.1:2302` and as LAN broadcast. A refused send leaves its socket unbound, which shows that nothing was sent. The allowed cases must work: UDP send and receive and a TCP connect on loopback, `localhost`, a lookup of this machine's name, a bind to the machine's first IPv4 address (it stays) and a UDP send and receive there. A send to that address's subnet broadcast address must be refused. The runner prints the refusals by caller and passes when the program reports all checks held, every refusal of its own calls named one of its targets (the subnet broadcast address as the program names it), the own addresses were read, and refusals from `dpnet.dll` show that DirectPlay goes through the same hooks.

12. **Multiplayer Runs (`multiplayer = true`)**:
   - The runner starts the staged `FLServer.exe` with the probe (role `server` in `FL_PROBE_ROLE`) as `FLServer.exe /c /p<port> /l<file>`: `/c` takes `FLServer.cfg` without the configuration dialog, `/l` writes FLServer's console log to `.out/<scenario>/<scenario>.server_console.txt`. The runner writes `FLServer.cfg` (version 3: name `fl_probe`, a description, no password, new players allowed, internet access off, 4 players, PvP on), so the server registers with no list server. When the probe logs `dplay_host` with `ok` (the DirectPlay session is hosted), the runner starts the game (role `client`) with `-s<address>:<port>`, which adds the server to the server list as a direct entry. After the game exits the runner posts `WM_CLOSE` to the server's windows (`CMainFrame::OnClose` shuts the server down), waits up to 60 s, and kills the server only if it is still running. The server's probe log and trace are `<scenario>.server.log.jsonl` and `<scenario>.server.trace.jsonl`.
   - Address: the client connects to this machine's own address (`mp_host = own`). With `127.0.0.1` DirectPlay's connect gets no answer: the server answers the client's enumeration queries at `127.0.0.1` but sends nothing back for its connect frames, and the connect ends with `DPNERR_NORESPONSE` (`0x80158510`). The server list shows the server through the direct entry; LAN enumeration by broadcast and IPv6 multicast stays refused.
   - User folders: each process gets its own user folder under `.staging/` (`fl_probe_mp_server`, `fl_probe_mp_client`); the probe answers `SHGetFolderPathA` for the documents, local application data and pictures folders with folders below it. The client's folder gets a copy of the owner's `PerfOptions.ini`. After the run both folders are copied to `.out/<scenario>/server_user` and `client_user` and removed; a folder left by an aborted run is removed before the next one starts. So the server never holds an account or character from an earlier run, and a scenario creates its character, under a fixed name, in every run. The game opens `FLSpew.txt` before the probe loads, so the client's spew file is still the owner's (`%LOCALAPPDATA%\Freelancer\FLSpew.txt`).
   - Registry: the game keeps the multiplayer account in `HKCU\Software\Microsoft\Microsoft Games\Freelancer\1.0` (`MPAccountName`, `MPAccountNameSig`), FLServer its MFC settings under `HKCU\Software\Microsoft\FLServer`. The probe serves both keys from memory (`RegOpenKeyA`, `RegOpenKeyExA`, `RegCreateKeyExA`, `RegQueryValueExA`, `RegSetValueExA`, `RegDeleteKeyA`, `RegDeleteValueA`, `RegCloseKey` in the game modules and `mfc140.dll`), so the owner's account and settings are neither read nor written; writes are logged as `registry_write`. The account is fixed: the MD5 text of the seed `fl_probe_mp_account` and its signature, passed to the client in `FL_PROBE_MP_ACCOUNT` and logged as `virtual_registry`.
   - DirectPlay: `IDirectPlay8Server::Host` gets `DPNSESSION_NODPNSVR`, so `dpnsvr.exe` does not start (logged as `dplay_host` with the session flags). The message handler each side gives DirectPlay is wrapped: `dplay_message` logs the connect result (`connect_complete` with `hr`), a connect indication on the server (`indicate_connect` with the player's address and the server's answer), players created and destroyed, and the end of the session; `dplay_connect` logs the client's `Connect` call with host and device addresses and its result.
   - Server ticks: FLServer has no `SwapBuffers`; its logic thread hands the client run permission once per server tick (`GiveClientRunPermission`, Common.dll), and the probe counts a frame there, logs `server_first_frame` once and writes the gameplay trace of section 7 for player id 1, the first client. The server runs on the real clock (its ticks follow real time and DirectPlay's timeouts need it), so its trace's `t` is real time; the game keeps the virtual clock, paced in real time.
   - Packet trace: each message the client sends through `CDPClient::Send` (RemoteServer.dll's import from DALib.dll) and each message the server sends through `CDPClientProxy::Send` (RemoteClient.dll's import) is a `packet` trace line with `side` (`client`, `server`), `to` (0 on the client; on the server the receivers numbered in the order of their first message), `id` (the first two bytes of the message, little-endian: channel × 256 + number, with channel 1 for common, 2 for server and 3 for client messages; `FLPACKET_*` in `src/include/RPC/Packet.h` is channel × 0x10000 + number, so `0x0201` is `FLPACKET_SERVER_CONNECTRESPONSE`), `size` and `hash` (FNV-1a of the bytes). `packet_hook` logs whether each import was patched.
   - `[expect]` keys starting with `server.` check the server's log; the `net_blocked.allow` patterns apply to both processes, `server.net_blocked.allow` to the server only. The run passes when the game's run passes and the server logged `dll_attach`, `net_guard`, `dplay_host` and `server_first_frame`, exited with code 0 without being killed, had no unexpected refused attempt and passed its checks. The summary holds the server's part under `server`; `firewall_prompts` lists the titles of Windows Firewall prompts open after the game exited (the runner leaves them as they are: the processes receive on the machine's own address, which can make Windows ask).

### Scenario INI Format

```ini
[probe]
max_seconds = 35
out_dir = docs/architecture/media/d3d8-to-d3d9-pipeline-rp9 ; optional repo-relative default
save_file = pilot_space_li01.fl                             ; optional fixture next to scenario
staged_save_name = fl_probe_pilot.fl                        ; must start with fl_probe_
char_name = fl_probe_pilot                                  ; matches [Player] name

[step_0]
action = wait
min_scene_frames = 5
seconds = 4.0

[step_1]
action = screenshot
path = intro-scene-solid.png

[step_2]
action = fill_mode
mode = wireframe

[step_3]
action = wait
frames = 3

[step_4]
action = screenshot
path = intro-scene-wireframe.png

[step_5]
action = quit
```

Supported `[probe]` settings:
- `max_seconds`: watchdog timeout in seconds (default `45`, at most `900`). The runner kills the process 15 s after it.
- `out_dir`: default repo-relative screenshot/video output directory.
- `save_file`, `staged_save_name`, `char_name`: optional single-player save fixture staging.
- `virtual_input`: `true` / `false` (auto-enabled when any input step is present).
- `video_width`, `video_height`, `video_fps`, `video_bitrate`: default H.264 `.mp4` recording settings (defaults: `960`, `540`, `30`, `2500000`).
- `trace_positions`: interval in seconds of the `positions` event (default `0`, off).
- `trace_npc_comm = <muted offset>, <lines offset>`: byte offsets of `m_CommMuted` and `m_CommLinesLeft` in `CContentNpcShip` for the staged Content.dll build; default off. Offsets that do not match the build give wrong values. `trace_npc_comm = pdb` reads both from the staged `Content.pdb` at run time.
- `virtual_clock = <fps>`: the virtual clock of section 6, `1 / fps` seconds per frame (default `0`, real clocks). `virtual_clock_pace = realtime | none` (default `realtime`).
- `render_device = auto | null`: `auto` (default) takes the device the session offers (section 2); `null` takes the null device even on a display, so nothing is drawn, screenshots are skipped or fail as without a display adapter, and no compositor holds `Present` back: with `virtual_clock_pace = none` the game runs as fast as it can also in a background window.
- `control_lookup = fast | full`: how `mouse_click` and `wait_control` find a control (section 3; default `fast`).
- `on_failure = quit | continue`: what a `mouse_click` whose control is not found, a `wait_control` past its time limit and its retries, and a `wait_event` past its time limit do (default `quit`): `quit` logs `scenario_stopped` with the step, its action, the reason, the selector and the awaited event (`wait_for`), skips the remaining steps and closes the game, and the runner prints `scenario stopped at step <n> (...)` and fails the run; `continue` skips the step and runs the next one (the run still fails).
- `multiplayer = true`: the run of section 12 (FLServer and the game on this machine). `mp_port`: the server's port (default `2402`). `mp_host`: the address the client connects to, `own` (default: this machine's first IPv4 address of an adapter that is up, link-local addresses excluded) or a literal that is loopback or one of this machine's addresses.
- `seed = <n> | off`: `srand` value for `freelancer.exe` and `Server.dll` (default `1` with the virtual clock, otherwise `off`).
- `trace = true`: the gameplay trace of section 7. `trace_interval`: game seconds between `state` samples (default `1.0`). `trace_radius`: metres around the player's ship for `state` samples (default `10000`; negative: the whole system).
- `fault_log = true`: the fault handler of section 8 (default off).
- `heap_check = <frames>`: heap validation every that many frames and at the quit (default `0`, off).
- `stage_file = <src> -> <dst>` (repeatable): copies `<src>` (relative to the scenario folder) to `<dst>` (relative to `tools/harnesses/.staging/`) before the game starts and removes it, with any folder left empty, afterwards. `<dst>` must not lie under `DATA`, `bin` or `EXE`. Content reads data files as `<data path>\<relative path>`, so a file staged as `fl_probe_msn/x.ini` is read by the game as `..\fl_probe_msn\x.ini` relative to `DATA`.

Supported `[step_N]` actions:
- `wait`: waits until `min_scene_frames` total 3D frames have rendered, then waits for `seconds`, `frames` (`SwapBuffers` calls), and `scene_frames` within the step.
- `fill_mode`: switches `mode` between `solid` and `wireframe`.
- `screenshot`: captures the current back buffer to `path` (resolved relative to `--out-dir` or `[probe] out_dir`). With `optional = true` the step is skipped, not failed, when the session has no D3D9 display adapter (render device `null`); the summary lists it under `skipped_screenshots`. Without it, and for `frame_dissect` and `video_start`, the runner stops with a message that names the step and the missing display adapter.
- `frame_dissect`: arms single-frame draw-call dissection on the next live 3D scene frame (`BeginScene` to `SwapBuffers`) and writes a complete bundle to `path` (or `--out-dir` / `[probe] out_dir` when omitted or `.`): `frame.json` (`schemaVersion: 1`, `kind: "fl-frame-capture"`), `final.png`, `stages/sNN.jpg` (full-resolution Q88 JPEG), `thumbs/dNNNN.jpg`, `masks/dNNNN.png`, and `assembly.mp4`. Supports optional `thumb_width` (`384`), `thumb_height` (`216`), `thumb_quality` (`60`), `assembly_video` (`true`/`false`), `video_width` (`960`), `video_height` (`540`), `video_fps` (`30`), and `video_bitrate` (`1000000`). Call stacks are captured via `CaptureStackBackTrace`, filtered to drop `RP9.dll` and `fl_probe.dll`, and resolved post-frame via DbgHelp against staged PDBs with repo-relative `src/...` paths.
- `video_start`: starts MP4 recording to `path` (optional `width`, `height`, `fps`, `bitrate` overrides).
- `video_stop`: finalizes and closes the active MP4 recording, logging frame count, duration, and file size.
- `key_down` / `key_up`: holds or releases `key` (supports single keys such as `W`, `S`, `A`, `D`, `SPACE`, `TAB`, `SHIFT`, `CTRL`, `ALT`, arrows, `F1`..`F12`, `VK_...`, modifier combos like `SHIFT+W`, or comma-separated lists).
- `key_tap`: presses `key`, holds for `frames` (default `2`) and optional `seconds`, then releases.
- `type_text`: types `text` into the control that has the input focus, one character every `char_frames` frames (default `2`). Each character is a `WM_CHAR` posted to the game window, as `TranslateMessage` makes it from a key press; the game's message pump (`KeyMapRouteInputMessage`) hands it to the focused control as a character event. `key_tap` sends `WM_KEYDOWN` / `WM_KEYUP` and the virtual key state; a character comes from those only through `TranslateMessage`, with the real keyboard state and layout, and only when no key binding of the game has taken the key, so text is typed with `type_text`. Logs `type_text` with the text and the number of characters. The name box of the multiplayer character creation page gets the focus from a click on it, and the page's `SelectShip` (Create) button is inactive, so a lookup does not find it, while the box is empty.
- `mouse_down` / `mouse_up`: presses or releases `button` (`left`, `right`, `middle`), optionally moving to `pos = x,y` first.
- `mouse_click`: moves to optional `pos = x,y` (`coords = auto|norm|pixel`), settles pointer hover, presses `button` for `frames` (default `2`), then releases.
- `mouse_click` with a control selector in place of `pos` clicks an interface control taken from the game's interface registry (section 3). Selector keys, all optional, all of which must hold: `control` (the Win3D name, such as `BuySellTradeButton`), `control_class` (the RTTI class name, such as `CNNButtonControl`), `control_parent` (the name of any ancestor, such as `NavBar` or `NN_Dealer`), `control_data` (the `CWinControl` user data, decimal or `0x` hex; the navigation bar tabs and room buttons keep their tooltip ids there). `region = x0, y0, x1, y1` is the normalized part of the client area the control lies in (default `0, 0, 1, 1`); the registry match must lie in it or close to it, and a scan covers it. `grid` sets the spacing of the scan's points in pixels (default `16`). `timeout` is the time in seconds the step waits for the control to appear (default `30`). A scan takes one frame per point, so a smaller region or a coarser grid makes it faster; with the virtual clock each frame also advances game time by `1 / fps` seconds.
- `wait_control`: waits until the control of the selector (keys and `region` as for `mouse_click`) is there (`state = present`, default) or not (`state = absent`), for at most `timeout` seconds (default `30`). Logs `wait_control_done`. With `retry_from = <step>` a step past its time limit goes back to that step (a click that the game has not taken yet, for example while a screen slides in), at most `retries` times (default `5`), and logs `wait_control_missed`; after the last retry, or without `retry_from`, it logs `wait_control_timeout`, which fails the run, and `on_failure` applies.
- `dump_controls`: logs every interface object of the registry as a `control` event, with `shown` for those that are active and visible, after a `dump_controls` event with the count and the camera values; without registry access it sweeps the region (`region`, `grid` as above) and logs every object hit.
- The game moves its cursor by the DirectInput mouse deltas times the mouse speed, so every move step also writes the target point into the game's cursor (`g_CursorX` / `g_CursorY` in `freelancer.exe`, addresses from the staged `freelancer.pdb`; logged once as `game_cursor`).
- `mouse_move`: smoothly interpolates pointer from optional `from = x0,y0` (defaults to current virtual cursor) to `to = x1,y1` over `seconds` and/or `frames` using `curve = smoothstep|linear` (`coords = auto|norm|pixel`; normalized `[0.0..1.0]` pairs scale resolution-independently across client dimensions).
- `wait_event`: waits until the game-event counter `event` (an event name such as `guide_not_followed`, or `mission_message.failure`) has reached `count` (default `1`) since the game started, or until `timeout` seconds (default `60`) have passed in this step. Logs `wait_event_done` or `wait_event_timeout`; a timeout fails the run, and `on_failure` decides whether the scenario ends there or continues with the next step.
- `quit`: posts `WM_CLOSE` to the game window.

### Expectations

`[expect]` holds checks the runner applies to the probe log after the run. `[expect.<name>]` holds further checks that apply only when the run is given `--expect <name>`; a scenario uses this for values that differ between two builds.

```ini
[expect]
guide_not_followed.min_count = 1
mission_message.failure.text_id = 23175

[expect.before]
guide_not_followed.fail_text_id = 0x44160000
```

- The key is `<event>.<field>` or `<event>.<type>.<field>`. It selects the first log event with that `event` name and, when given, that `type` value, and compares its `field` with the value.
- The fields `min_count` and `max_count` compare the number of matching events instead (at least / at most the value).
- Values that parse as numbers (decimal or `0x` hex) compare as numbers; other values compare as case-insensitive text.
- A run passes when every check holds and no `wait_event_timeout`, `wait_control_timeout`, `control_not_found`, `fault` (section 8) or failed `heap_check` was logged. The summary lists each check with the observed value (`expect`), the traced `guide_not_followed`, `mission_message` and `tether_object` events (`game_events`), `passed`, the staged binaries folder (`bin`) and a short SHA-256 of its `Content.dll`, the render device (`render_device`), the answered message boxes (`message_boxes`) and the skipped optional screenshots (`skipped_screenshots`) and the control selectors without a match (`controls_not_found`). The exit code is `0` for a pass and `1` otherwise.

### S3-02 Test Missions (`scenarios/s302_*.ini`)

`s302_guide.ini` checks the fail text id of `GUIDE_NOT_FOLLOWED` (`CContentNpcShip::OnCommLineDone`, `src/Game/Content/NPCs/ContentNpcShip.cpp`) for a Guide directive. `s302_gotovec.ini` runs the same set-up with a GotoVec directive and checks its call-back line sequence.

- Fixtures in `scenarios/s302/`: a save per variant (`s302_<variant>_save.fl`, the `pilot_space_li01.fl` player with `[StoryInfo] Mission = GenericMission, ..\fl_probe_msn\s302_<variant>.ini` and `MissionNum = 1`) and a text mission script per variant (`s302_<variant>_msn.ini`), staged as `.staging/fl_probe_msn/s302_<variant>.ini`.
- Loading the save makes `CStory::OnLoad` create a `GenericMission` controller that loads the staged script and starts it.
- The script reuses M02's King (`npc_ship_file = missions\m02\npcships.ini`, voice `King`, which has call-back lines). On `Cnd_SpaceEnter` it turns random population off; 3 s later it spawns King 140 m from the player with the objective list `s302_lead`:
  - Guide variant: `Guide = Player, 0, 0, 100, goto_no_cruise, -20000, 150, -26700, 500, false, 30, 300, 600` (tether far range 600, no fail text).
  - GotoVec variant: `GotoVec = goto_no_cruise, -20000, 150, -26700, 500, false, 30, Player, 300, 600, 1, 23175`.
  - The directive mutes King's comm for 10 s (`MuteNpcShip`), and a tether or lead event during the mute is dropped. The speed cap of 30 makes King leave the 600 m range after the mute ends.
- The save faces west (`rotate = 0, 90, 0`), away from the guide destination. King's tether and lead call-back lines count down from 5 (`m_CommLinesLeft`); at 0 King's controller gets `GUIDE_NOT_FOLLOWED` and the mission fails with `DisplayMissionMessage(..., MISSION_MSG_FAILURE)`.
- Each lead or tether status change plays a line and queues a 30 s timer that repeats it once. `NpcShipEventList::HandleMessage` sets the event's timer id to 0 after the repeat, which also drops the timer the repeat queued, so a status that does not change is reported twice. A tether or lead entry calls `NpcShipEventList::StartTimer`, which sets the count back to 5.
- The screenshots of both variants are `optional`, so the event checks also run in a session without a display adapter.
- Guide steps: screenshot at start, 37.5 s idle (King reports FOLLOW_FLAT twice and switches to following), full throttle west (FOLLOW_NEG, then GOTO_NEG and its 30 s repeat), `wait_event guide_not_followed` (150 s), `wait_event mission_message.failure` (20 s), screenshot of the failure, quit.
- GotoVec steps: screenshot at start, 17 s idle, full throttle west (TETHER_EXIT_FAR, then its repeat), `wait_event tether_object` count 2 (60 s), 45 s wait, screenshot, quit. The count stops at 3, and no `GUIDE_NOT_FOLLOWED` follows.
- Expected values: the Guide variant reports the float bits of 600.0 (`0x44160000`) for a build without the S3-02 change (`[expect.before]`) and `1`, shown as text `0x5462`, for a build with it (`[expect.after]`). The GotoVec variant expects exactly two `tether_object` and two `send_comm` events and no `guide_not_followed` or failure message, for any build.

### Usage

```powershell
# Compile tools/harnesses/fl_probe/build/fl_probe.dll (32-bit x86)
python -m tools.harnesses.fl_probe build

# Run a scenario against staged freelancer.exe -w
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/menu_rp9_wireframe.ini
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_save_pilot.ini
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_flight_video.ini
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini

# Override output directory
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/menu_rp9_wireframe.ini --out-dir path/to/out

# Stage the game binaries from another folder (default: bin/) and apply [expect.before]
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/s302_guide.ini --bin path/to/old/bin --expect before
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/s302_guide.ini --expect after
```

`--bin <dir>` stages `freelancer.exe`, the DLLs, PDBs and config templates from `<dir>` instead of `bin/`. When the folder differs from the one staged last, every file is copied again.

`--set key=value` (repeatable, `run`, `repeat` and `compare`) replaces a `[probe]` setting of the scenario for this run, for the runner and the probe (environment variable `FL_PROBE_SET`), e.g. `--set virtual_clock=0 --set seed=off` for a run with the game's own clocks.

### Comparing Runs and Builds

```powershell
# Run a scenario three times on bin/ and compare each trace with the first
python -m tools.harnesses.fl_probe repeat tools/harnesses/fl_probe/scenarios/regress_combat.ini --runs 3

# Run a scenario on two binary folders and compare the traces
python -m tools.harnesses.fl_probe compare tools/harnesses/fl_probe/scenarios/regress_combat.ini --bin .agent-tools/harness-s302/bin_base --bin bin

# Compare two existing traces
python -m tools.harnesses.fl_probe compare-traces a.trace.jsonl b.trace.jsonl --tolerance frames=30,pos=50,vel=5,rot=5,hull=1

# Run every regression scenario once on bin/
python -m tools.harnesses.fl_probe suite

# Run two regression scenarios on bin/
python -m tools.harnesses.fl_probe suite --only trade --only launch

# Run every regression scenario at real-time pace
python -m tools.harnesses.fl_probe suite --pace realtime

# Run every regression scenario on two binary folders and require equal traces
python -m tools.harnesses.fl_probe suite --bin .agent-tools/harness-s302/bin_base --bin bin --exact

# Prove the network guard without the game (section 11)
python -m tools.harnesses.fl_probe net-guard-test
```

- `suite` runs every `scenarios/regress_*.ini`, or with `--only <name>` (repeatable) those whose file stem, or stem without `regress_`, matches the name (`*` and `?` allowed). With one `--bin` folder (or none: `bin/`) each scenario runs once, with two on both (A, then B). A scenario passes when every run passes its checks: it runs to the end (no `scenario_stopped`, no `wait_event_timeout`, no `wait_control_timeout`, no `control_not_found`), its `[expect]` entries hold, the log has no `fault` and no failed `heap_check`, and every refused network attempt is an expected one. With two folders and `--exact` the traces of A and B must also be the same, as `compare` checks them. It prints one line per scenario (`passed`, `failed`, or with `--exact` `same` or `differ` with the comparison's detail, then the run times and the refused network attempts), then a verdict line with the counts and the total time, and exits with `0` only when every scenario passed (or is `same` with `--exact`). A run that cannot start or writes no trace is `failed (<reason>)`, and the suite goes on with the next scenario. `--set`, `--expect`, `--tolerance`, `--ignore-event` and `--force-build` apply to every run. The regression scenarios run unpaced on the null render device (`virtual_clock_pace = none`, `render_device = null`), as fast as the game runs; `--pace realtime` holds every frame to real time, the mode for checks of changes to timing-dependent code (frame times, sound, anything that reads the real clock).
- `repeat` writes `<scenario>.run<n>.trace.jsonl`; `compare` writes `<scenario>.A.trace.jsonl` and `<scenario>.B.trace.jsonl` (and the matching logs) under `.out/<scenario>/`. Each run must pass its `[expect]` checks.
- Without `--tolerance` the comparison is exact: line by line, frame numbers and every value included. This is the mode for runs with the virtual clock, which repeat exactly.
- With `--tolerance frames=..,pos=..,vel=..,rot=..,hull=..` (missing keys are `0`) each event kind is compared as its own sequence, so a different interleaving of kinds is accepted: the fields must be equal except `f`, `t` and `frame`, whose frame numbers may differ by `frames`; `state` samples are paired in order and their objects must be the same ships, with positions within `pos` metres per axis, velocities within `vel` m/s per axis, orientations within `rot` degrees (angle between the two rotations) and hull and shield within `hull`.
- `--ignore-event <kind>` (repeatable) leaves a trace event kind out of the comparison.
- The result is `same (<mode>, <n> trace lines)` with exit code `0`, or `differ (<mode>): <detail>` with the first differing line of each trace (line number after the ignored kinds are removed) and both paths, exit code `1`. `<detail>` names the first differing field (`.objs[3].pos[0]`), a value beyond tolerance (`state: objs[id 21].rot beyond tolerance`) or the line where one trace ends.

### Regression Scenarios (`scenarios/regress_*.ini`)

Single-player scenarios with the virtual clock (60 fps, seed 1), the gameplay trace, the fault log and heap checks, for `suite`, `repeat` and `compare`. They run unpaced on the null render device (`virtual_clock_pace = none`, `render_device = null`), so a run takes as long as the game needs to compute its frames; `--pace realtime` (`suite`) or `--set virtual_clock_pace=realtime` runs them at the game's own speed. They start from the fixtures in `scenarios/regress/` (the `pilot_space_li01.fl` player in Li01 at `-33000, 150, -26800`, 1 km from trade lane ring `Li01_Trade_Lane_Ring_147`); the mission variants load a text mission script through `[StoryInfo] Mission = GenericMission, ..\fl_probe_msn\<name>.ini`, as the S3-02 test missions do. Autopilot orders come from the mission scripts because the target keys do not select an object in these runs (`T` leaves the player's target at 0). A scenario passes when it runs to its end, its events occur (`[expect]`), and the log has no fault, no failed heap check and no unexpected refused network attempt; steps that wait for the game wait for an event or a control, and only flight and combat durations are given in seconds.

- `regress_free_flight.ini`: `regress/goto_msn.ini` gives the player's ship `GotoVec = goto_cruise` to a waypoint 8 km west; the ship turns, charges the cruise engine, cruises at 300 m/s and stops at the waypoint after about 40 s. After 55 s full throttle (`W`) for 5 s and `SHIFT+W` (cruise) for 10 s by hand. Random population runs, so the trace also records NPC traffic. Expects the directive (`submit_directive`).
- `regress_lane_traffic.ini`: the player idles for 120 s while random population formations arrive, fly, dock at Planet Manhattan's ring and use the trade lane; positions of every ship within 10 km every 2 s. Expects at least 20 `submit_directive` events.
- `regress_dock.ini`: `regress/dock_msn.ini` turns random population off and gives the player's ship `Dock = Li01_08`; the ship flies to the station on autopilot and docks after about 45 s. The scenario ends at the dock (`docked`).
- `regress_combat.ini`: `regress/combat_msn.ini` turns random population off, makes the player invulnerable and spawns two Liberty Rogue fighters and two Liberty Navy elites, hostile to each other, 700 m from the passive player, and runs for 90 s. The trace records their targets, hull and shield values and the destroyed ships (in the reference run the Navy destroys both Rogues by 65 s). Expects the four ships, a ship in sights (`ship_in_sights`) and at least two ships gone (`despawn`).
- `regress_launch.ini`: as `regress_dock.ini` up to the dock; then a click on the navigation bar's launch tab (`control_parent = NavBar`, `control_data = 0x196c`) as soon as it is there, repeated until the tab is gone (a click while the base screen is still coming up has no effect). After `launched`, 5 s, then full throttle for 10 s takes the ship clear of the station.
- `regress_trade.ini`: as `regress_dock.ini` up to the dock; then clicks on the commodity trader room button (`control_data = 0x527`, repeated until the trader tab is there) and the trader tab (`0x1969`, repeated until it is gone) of the navigation bar, which open the dealer window (`NN_Dealer` in `NN_Inventory`); after the dealer's first row has appeared, on that row (`ItemView01` of `NN_Dealer`) and `BuySellTradeButton`, which buys one unit; after the money change, on the player's first row (`ItemView01` of `NN_Inventory`, the bought good) and `BuySellTradeButton`, which sells it. The scenario ends after the second money change; the trace's `money` and `cargo` events record both transactions (2000 credits, 140 after the purchase, 2000 after the sale; the good appears in and leaves the cargo list).
- Every click goes through the game's input path: the probe moves the virtual mouse, the game picks the control under the cursor and handles the button press and release as for a real click. No game function is called directly.
- A run's trace is the same between builds and between runs as long as the clicks land on the same frames; a different lookup (a control that needs the spiral in one run and not in another) or real input moves them. The pass criterion does not compare traces; `compare`, `repeat` and `suite --exact` do.
- A game window in front receives real mouse and keyboard input, which changes the trace of a run without virtual input (`combat`, `dock`, `free_flight`, `lane_traffic`). The probe logs `foreground` when its window becomes or stops being the real foreground window; the run summary lists the frame ranges (`foreground_frames`), and `suite` adds `window in the foreground in run <label>` to the scenario's line. With a D3D9 device a window in the background renders at about 60 frames per second even unpaced (the compositor holds `Present` back), which is why the scenarios take the null device.

### Multiplayer Scenarios (`scenarios/mp_*.ini`)

Multiplayer runs (section 12) with the gameplay trace on both sides, the fault log and heap checks. They run at real-time pace: the server and DirectPlay's timers run on the real clock, and the client's virtual clock, unpaced, would run ahead of both. Every step waits for its control (with `retry_from` where a click can come too early) or for an event; the checks hold the expected refused network attempts (`net_blocked.allow = *:1900, ff02::130, [ff02::130]:*`: UPnP discovery and the IPv6 LAN enumeration).

- `mp_join_space.ini`: main menu Multiplayer, the prompts answered with Yes until the server list is there (two prompts come one after the other); the server's row until Connect is active (the row appears once the server has answered the client's enumeration), Connect; New Character, the name box, the name `fl_probe_pilot` (`type_text`), Create; the character's row until Load is active, Load; in the base the launch tab until the navigation bar is gone; once the space HUD is there (`HUD_Status`, after the launch scene of the planet base), 10 s with full throttle. The server's log has `entered_base` and `launched`.
- `mp_trade.ini`: the same join steps; in the base the commodity trader room and the trader tab, one unit bought from the dealer's first row and sold again from the player's list. Before the sale the probe clicks the player's row until the dealer is in sell mode (`SellArrow` there, `BuyArrow` gone): the dealer's own selection decides between buy and sell, and in a multiplayer run the server's answer to the purchase can bring it back after the click on the player's row. The server's log has `entered_base` and exactly three `money_changed` events (the money at load, the purchase, the sale) and at least three `cargo_changed` events.
