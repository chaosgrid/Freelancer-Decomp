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
   - When running on a non-interactive Windows desktop where legacy `Direct3DCreate9` reports `D3DERR_NOTAVAILABLE`, `fl_probe.dll` automatically engages a `Direct3DCreate9Ex` IAT wrapper on `RP9.dll` (translating `D3DPOOL_MANAGED` textures to `D3DUSAGE_DYNAMIC | D3DPOOL_DEFAULT` and normalizing `S_PRESENT_OCCLUDED` to `GR_OK`). On interactive desktops, legacy `Direct3DCreate9` runs unmodified.

3. **In-Process Virtual Input Injection**:
   - Enabled automatically whenever a scenario contains input steps (or via `[probe] virtual_input = true`), without touching host OS cursor position or physical keyboard state, and working identically on unfocused windows or non-interactive desktops.
   - Patches `DINPUT8.dll!DirectInput8Create` to serve an in-memory `IDirectInput8A` / `IDirectInputDevice8A` (`GUID_SysMouse`) providing buffered button transitions (`GetDeviceData`) and immediate button/axis state (`GetDeviceState`), avoiding exclusive hardware acquisition.
   - Patches `USER32.dll` input/focus APIs (`GetForegroundWindow`, `GetFocus`, `GetActiveWindow`, `GetCursorPos`, `SetCursorPos`, `ShowCursor`, `GetKeyState`, `GetAsyncKeyState`) across `freelancer.exe`, `imeui.dll`, and `Common.dll`, plus subclasses the main window `WndProc` to shield against external `WM_ACTIVATEAPP(FALSE)` and `WM_KILLFOCUS`.
   - Synthesizes `WM_KEYDOWN`/`WM_KEYUP` (preserving scan codes and repeat/transition bits) and `WM_MOUSEMOVE` messages directly to the game window.

4. **Media Foundation MP4 Video Capture**:
   - Captures pre-present back buffers via `LockBuffer`/`UnlockBuffer` directly in `SwapBuffers`, bilinear-downscales BGRA frames to preserve thin wireframe geometry, and encodes H.264 `.mp4` natively via Windows Media Foundation `IMFSinkWriter` (`MFVideoFormat_RGB32` with explicit positive `MF_MT_DEFAULT_STRIDE` for top-down orientation).
   - Frame capture pacing targets `[probe] video_fps` using `QueryPerformanceCounter` timestamps so variable engine framerates play back at real-time speed, and active recordings finalize automatically if `quit` or watchdog shutdown triggers.

5. **Clean Exit & Profile Safety**:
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
- `max_seconds`: watchdog timeout in seconds (default `45`).
- `out_dir`: default repo-relative screenshot/video output directory.
- `save_file`, `staged_save_name`, `char_name`: optional single-player save fixture staging.
- `virtual_input`: `true` / `false` (auto-enabled when any input step is present).
- `video_width`, `video_height`, `video_fps`, `video_bitrate`: default H.264 `.mp4` recording settings (defaults: `960`, `540`, `30`, `2500000`).

Supported `[step_N]` actions:
- `wait`: waits until `min_scene_frames` total 3D frames have rendered, then waits for `seconds`, `frames` (`SwapBuffers` calls), and `scene_frames` within the step.
- `fill_mode`: switches `mode` between `solid` and `wireframe`.
- `screenshot`: captures the current back buffer to `path` (resolved relative to `--out-dir` or `[probe] out_dir`).
- `frame_dissect`: arms single-frame draw-call dissection on the next live 3D scene frame (`BeginScene` to `SwapBuffers`) and writes a complete bundle to `path` (or `--out-dir` / `[probe] out_dir` when omitted or `.`): `frame.json` (`schemaVersion: 1`, `kind: "fl-frame-capture"`), `final.png`, `stages/sNN.jpg` (full-resolution Q88 JPEG), `thumbs/dNNNN.jpg`, `masks/dNNNN.png`, and `assembly.mp4`. Supports optional `thumb_width` (`384`), `thumb_height` (`216`), `thumb_quality` (`60`), `assembly_video` (`true`/`false`), `video_width` (`960`), `video_height` (`540`), `video_fps` (`30`), and `video_bitrate` (`1000000`). Call stacks are captured via `CaptureStackBackTrace`, filtered to drop `RP9.dll` and `fl_probe.dll`, and resolved post-frame via DbgHelp against staged PDBs with repo-relative `src/...` paths.
- `video_start`: starts MP4 recording to `path` (optional `width`, `height`, `fps`, `bitrate` overrides).
- `video_stop`: finalizes and closes the active MP4 recording, logging frame count, duration, and file size.
- `key_down` / `key_up`: holds or releases `key` (supports single keys such as `W`, `S`, `A`, `D`, `SPACE`, `TAB`, `SHIFT`, `CTRL`, `ALT`, arrows, `F1`..`F12`, `VK_...`, modifier combos like `SHIFT+W`, or comma-separated lists).
- `key_tap`: presses `key`, holds for `frames` (default `2`) and optional `seconds`, then releases.
- `mouse_down` / `mouse_up`: presses or releases `button` (`left`, `right`, `middle`), optionally moving to `pos = x,y` first.
- `mouse_click`: moves to optional `pos = x,y` (`coords = auto|norm|pixel`), settles pointer hover, presses `button` for `frames` (default `2`), then releases.
- `mouse_move`: smoothly interpolates pointer from optional `from = x0,y0` (defaults to current virtual cursor) to `to = x1,y1` over `seconds` and/or `frames` using `curve = smoothstep|linear` (`coords = auto|norm|pixel`; normalized `[0.0..1.0]` pairs scale resolution-independently across client dimensions).
- `quit`: posts `WM_CLOSE` to the game window.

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
```
