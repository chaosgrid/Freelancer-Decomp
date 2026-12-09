# In-Game Test Harnesses (`tools/harnesses/`)

## `fl_probe`: In-Game DACOM `[Libraries]` Probe

`fl_probe` is a standalone 32-bit x86 Windows DLL and Python scenario runner that exercises the compiled Freelancer runtime (`freelancer.exe` + `DATA/`) end-to-end without modifying `src/`, `bin/`, or `DATA/`.

### How It Works

1. **Isolated Staging (`tools/harnesses/.staging/`)**:
   - `runner.py` creates an isolated runtime layout under `tools/harnesses/.staging/`:
     - `DATA` directory junction pointing to `<repo_root>/DATA`
     - `EBUEula.dll`, `EULA.RTF`, and `EXE/gundll.dll` copied from the repo root / `EXE/`
     - Runtime executables, DLLs, PDBs, and config templates copied from `bin/` alongside the compiled `fl_probe.dll`
   - Staged `DACOM.INI` adds `LOCKABLE_BACKBUFFER = true` under `[RenderPipeline]` and appends `fl_probe.dll` to `[Libraries]`.
   - Staged `freelancer.ini` disables `[Startup]` `movie_file` playback, enables `[Developer] run_when_inactive = true` so background windowed frames render, and optionally injects `[Login]` (`name = SinglePlayer`, `char = <name>`) to boot straight into a saved game.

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

4. **Media Foundation MP4 Video Capture**:
   - Captures pre-present back buffers via `LockBuffer`/`UnlockBuffer` directly in `SwapBuffers`, bilinear-downscales BGRA frames to preserve thin wireframe geometry, and encodes H.264 `.mp4` natively via Windows Media Foundation `IMFSinkWriter` (`MFVideoFormat_RGB32` with explicit positive `MF_MT_DEFAULT_STRIDE` for top-down orientation).
   - Frame capture pacing targets `[probe] video_fps` using `QueryPerformanceCounter` timestamps so variable engine framerates play back at real-time speed, and active recordings finalize automatically if `quit` or watchdog shutdown triggers.

5. **Game-Event Trace (Content.dll)**:
   - Content.dll is loaded by Server.dll after the probe attaches, and a loaded save can start its story mission within the same frame. The probe therefore hooks `LoadLibraryA` in the loader chain (`freelancer.exe`, `rpclocal.dll`, `Server.dll`) and patches Content.dll's import table as soon as it is loaded; `SwapBuffers` repeats the check every frame. The hooks call the original Server.dll functions.
   - Hooked imports from `Server.dll`, each written to the probe log as one event with the frame number:
     - `pub::Controller::_SendMessage`: event named after the message (`guide_not_followed`, `lead_object`, `tether_object`, `player_mission_changed`, `mission_start`, ...; `controller_message` for ids outside 0x1000..0x1011), with `controller` and `msg`. Decoded payloads: `guide_not_followed` has `ship_id`, `no_fail`, `fail_text_id`, `fail_text_id_hex`; `lead_object` has `ship_id`, `watched_id`, `progress`, `value`; `tether_object` has `ship_id`, `watched_id`, `released`; `player_mission_changed` has `mission_controller`, `player_id`.
     - `pub::Player::DisplayMissionMessage`: event `mission_message` with `type` (`failure`, `success`, `objective`, `history`, ...), `type_id`, `text_id` / `text_id_hex` (the mad-lib id of the FmtStr, i.e. the displayed text id), `has_values`, `broadcast`.
     - `pub::SpaceObj::SendComm`: event `send_comm` with `sender`, `target`, `voice`, `line_count`, `first_line`, `duration`.
     - `pub::AI::SubmitDirective`: event `submit_directive` with `ship_id`, `op_type`, `priority`, `result`; a goto op (`op_type` 3) adds `goto_kind`, `dest`, `max_speed`, `tether_object`, `tether_near`, `tether_far`.
     - `pub::SetTimer`: event `set_timer` with `controller`, `timer_id`, `user_data`, `timeout`.
   - The `content_hooks` event records the Content.dll base address and which of the five imports were patched.
   - `npc_ship_created` also logs `ship_id`. With `[probe] trace_positions` set, a `positions` event lists the player ship and the ships named in `submit_directive` with their positions; with `trace_npc_comm` also set, it adds `npc_comm` with `muted` and `lines_left` of each `CContentNpcShip` announced by `npc_ship_created`.
   - Every traced event increments a counter under its event name; `mission_message` also counts under `mission_message.<type>`. The `wait_event` step waits on these counters.

6. **Modal Dialogs**:
   - A message box blocks the game thread until it is answered. The probe patches `MessageBoxA` / `MessageBoxW` in `freelancer.exe`, `Common.dll` and `dacom.dll` and `DialogBoxParamA` (low-machine warning, template `0x82`) in `freelancer.exe`, answers them itself and logs a `message_box` event with `caption`, `text`, `type` and `answer`.
   - Answers: Yes for Yes/No boxes (the critical warning "continue without sound?", which DALib raises when DirectSound has no device, as in a disconnected session), Ignore for Abort/Retry/Ignore (asserts), Cancel for Retry/Cancel, OK otherwise; 1 (continue) for the low-machine warning. A fatal error box is answered with OK and the game exits with code 1.
   - The runner lists the answered boxes when the game exits with a non-zero code or is killed, and on a hard timeout also the game's visible windows with their texts.

7. **Clean Exit & Profile Safety**:
   - On completion (`action = quit`) or `max_seconds` timeout, `fl_probe.dll` clears virtual input state, finalizes any open video writer, and posts `WM_CLOSE` to the game window so `WinMain` tears down cleanly and returns `0`.
   - Any staged `.fl` save file under `<CSIDL_PERSONAL>/My Games/Freelancer/Accts/SinglePlayer/` uses a dedicated `fl_probe_*` filename and is removed in a `finally:` block, alongside restoring `PerfOptions.ini` and `AutoSave.fl`.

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
- `trace_npc_comm = <muted offset>, <lines offset>`: byte offsets of `m_CommMuted` and `m_CommLinesLeft` in `CContentNpcShip` for the staged Content.dll build (read from its PDB, e.g. `llvm-pdbutil dump -types Content.pdb`); default off. Offsets that do not match the build give wrong values.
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
- `mouse_down` / `mouse_up`: presses or releases `button` (`left`, `right`, `middle`), optionally moving to `pos = x,y` first.
- `mouse_click`: moves to optional `pos = x,y` (`coords = auto|norm|pixel`), settles pointer hover, presses `button` for `frames` (default `2`), then releases.
- `mouse_move`: smoothly interpolates pointer from optional `from = x0,y0` (defaults to current virtual cursor) to `to = x1,y1` over `seconds` and/or `frames` using `curve = smoothstep|linear` (`coords = auto|norm|pixel`; normalized `[0.0..1.0]` pairs scale resolution-independently across client dimensions).
- `wait_event`: waits until the game-event counter `event` (an event name such as `guide_not_followed`, or `mission_message.failure`) has reached `count` (default `1`) since the game started, or until `timeout` seconds (default `60`) have passed in this step. Logs `wait_event_done` or `wait_event_timeout`; after a timeout the scenario continues with the next step, and the runner reports the run as failed.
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
- A run passes when every check holds and no `wait_event_timeout` was logged. The summary lists each check with the observed value (`expect`), the traced `guide_not_followed`, `mission_message` and `tether_object` events (`game_events`), `passed`, the staged binaries folder (`bin`) and a short SHA-256 of its `Content.dll`, the render device (`render_device`), the answered message boxes (`message_boxes`) and the skipped optional screenshots (`skipped_screenshots`). The exit code is `0` for a pass and `1` otherwise.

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
