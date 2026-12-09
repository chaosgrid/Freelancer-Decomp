"""Build, stage, execute, and verify fl_probe scenarios against Freelancer."""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path
from typing import Any


PACKAGE_DIR = Path(__file__).resolve().parent
HARNESSES_DIR = PACKAGE_DIR.parent
REPO_ROOT = HARNESSES_DIR.parent.parent
STAGING_DIR = HARNESSES_DIR / ".staging"
BUILD_DIR = PACKAGE_DIR / "build"
DEFAULT_OUT_ROOT = PACKAGE_DIR / ".out"
# Ceiling for a scenario's max_seconds; the process is killed 15 s after it.
MAX_RUN_SECONDS = 900.0
# Trace events copied into the run summary (the full trace stays in the log).
GAME_EVENTS_IN_SUMMARY = {"guide_not_followed", "mission_message", "tether_object", "content_hooks"}


def find_vswhere() -> Path | None:
    candidates = []
    for env_var in ("ProgramFiles(x86)", "ProgramFiles"):
        base = os.environ.get(env_var)
        if base:
            candidates.append(Path(base) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return None


def find_vcvars32() -> Path:
    vswhere = find_vswhere()
    if vswhere is not None:
        try:
            res = subprocess.run(
                [
                    str(vswhere),
                    "-latest",
                    "-products",
                    "*",
                    "-requires",
                    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                    "-property",
                    "installationPath",
                ],
                capture_output=True,
                text=True,
                check=False,
                timeout=10,
            )
            for line in res.stdout.splitlines():
                install = Path(line.strip())
                vc = install / "VC" / "Auxiliary" / "Build" / "vcvars32.bat"
                if vc.is_file():
                    return vc
        except OSError:
            pass

    for env_var in ("ProgramFiles", "ProgramFiles(x86)"):
        base = os.environ.get(env_var)
        if not base:
            continue
        vs_root = Path(base) / "Microsoft Visual Studio"
        if not vs_root.is_dir():
            continue
        for year_or_ver in ("18", "2022", "2019"):
            for edition in ("Community", "Professional", "Enterprise", "BuildTools"):
                vc = vs_root / year_or_ver / edition / "VC" / "Auxiliary" / "Build" / "vcvars32.bat"
                if vc.is_file():
                    return vc

    raise FileNotFoundError(
        "Unable to locate vcvars32.bat via vswhere.exe or standard Visual Studio install paths."
    )


def get_user_freelancer_dir() -> Path:
    # CSIDL_PERSONAL = 5 (matches GetUserDataPath in Common.dll)
    buf = ctypes.create_unicode_buffer(260)
    hr = ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, buf)
    if hr != 0 or not buf.value:
        raise RuntimeError(f"SHGetFolderPathW(CSIDL_PERSONAL) failed with HRESULT={hr:#x}")
    return Path(buf.value) / "My Games" / "Freelancer"


def build_probe(force: bool = False) -> Path:
    cpp_path = PACKAGE_DIR / "fl_probe.cpp"
    if not cpp_path.is_file():
        raise FileNotFoundError(f"Missing probe source: {cpp_path}")

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    dll_path = BUILD_DIR / "fl_probe.dll"
    obj_path = BUILD_DIR / "fl_probe.obj"
    pdb_path = BUILD_DIR / "fl_probe.pdb"
    lib_path = BUILD_DIR / "fl_probe.lib"

    sources = [cpp_path, *PACKAGE_DIR.glob("*.h")]
    newest_source = max(p.stat().st_mtime for p in sources)
    if not force and dll_path.is_file() and dll_path.stat().st_mtime >= newest_source:
        return dll_path

    vcvars = find_vcvars32()
    build_cmd = BUILD_DIR / "_build.cmd"
    build_cmd.write_text(
        "@echo off\r\n"
        f'call "{vcvars}" >nul || exit /b 1\r\n'
        "cl /nologo /LD /std:c++17 /arch:IA32 /fp:precise /MD /O2 /Oy- /W4 "
        "/DWIN32 /D_CRT_SECURE_NO_WARNINGS /D_ITERATOR_DEBUG_LEVEL=1 /EHsc "
        f'/Fo"{obj_path}" /Fd"{pdb_path}" "{cpp_path}" '
        f'/Fe"{dll_path}" /link /IMPLIB:"{lib_path}"\r\n',
        encoding="ascii",
    )
    res = subprocess.run(
        ["cmd.exe", "/d", "/c", str(build_cmd)],
        cwd=str(BUILD_DIR),
        capture_output=True,
        text=True,
        check=False,
        timeout=120,
    )
    if res.returncode != 0 or not dll_path.is_file():
        raise RuntimeError(
            f"Building fl_probe.dll failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}"
        )
    return dll_path


def parse_scenario(scenario_path: Path) -> dict[str, Any]:
    probe_meta: dict[str, str] = {}
    stage_files: list[str] = []
    expect_sets: dict[str, list[tuple[str, str]]] = {}
    steps: list[tuple[int, dict[str, str]]] = []
    cur_section = ""
    cur_step: dict[str, str] | None = None

    raw = scenario_path.read_text(encoding="utf-8")
    for raw_line in raw.splitlines():
        line = raw_line.split(";", 1)[0].strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            cur_section = line[1:-1].strip().lower()
            cur_step = None
            if cur_section == "expect" or cur_section.startswith("expect."):
                expect_sets.setdefault(cur_section[len("expect."):] if "." in cur_section else "", [])
            if cur_section.startswith("step_"):
                idx_str = cur_section[5:]
                if idx_str.isdigit():
                    cur_step = {"_section": cur_section}
                    steps.append((int(idx_str), cur_step))
            continue
        if "=" not in line:
            continue
        key, val = (p.strip() for p in line.split("=", 1))
        key_l = key.lower()
        if cur_section == "probe":
            if key_l == "stage_file":
                stage_files.append(val)
            else:
                probe_meta[key_l] = val
        elif cur_section == "expect" or cur_section.startswith("expect."):
            set_name = cur_section[len("expect."):] if "." in cur_section else ""
            expect_sets.setdefault(set_name, []).append((key_l, val))
        elif cur_step is not None:
            cur_step[key_l] = val

    steps.sort(key=lambda item: item[0])
    ordered_steps = [st for _, st in steps]
    if not ordered_steps:
        raise ValueError(f"Scenario {scenario_path} defines no [step_N] entries")

    return {
        "probe": probe_meta,
        "stage_files": stage_files,
        "expect_sets": expect_sets,
        "steps": ordered_steps,
    }


def resolve_stage_files(scenario_path: Path, entries: list[str]) -> list[tuple[Path, Path]]:
    """Resolve `stage_file = <src> -> <dst>` entries: src relative to the scenario folder,
    dst relative to the staging folder and outside its DATA, bin and EXE folders."""
    resolved: list[tuple[Path, Path]] = []
    staging_root = STAGING_DIR.resolve()
    for entry in entries:
        if "->" not in entry:
            raise ValueError(f"stage_file needs '<src> -> <dst>': {entry!r}")
        src_raw, dst_raw = (p.strip() for p in entry.split("->", 1))
        src = Path(src_raw)
        src = src if src.is_absolute() else (scenario_path.parent / src).resolve()
        if not src.is_file():
            raise FileNotFoundError(f"stage_file source not found: {src}")
        dst_rel = Path(dst_raw.replace("\\", "/"))
        parts = [p.lower() for p in dst_rel.parts]
        if dst_rel.is_absolute() or not parts or ".." in parts:
            raise ValueError(f"stage_file destination must be a plain relative path: {dst_raw!r}")
        if parts[0] in ("data", "bin", "exe"):
            raise ValueError(f"stage_file destination must not be under DATA, bin or EXE: {dst_raw!r}")
        dst = (staging_root / dst_rel).resolve()
        dst.relative_to(staging_root)
        resolved.append((src, dst))
    return resolved


def remove_staged_files(staged: list[Path]) -> None:
    staging_root = STAGING_DIR.resolve()
    for dst in staged:
        if dst.exists():
            dst.unlink()
        parent = dst.parent
        while parent != staging_root and parent.is_dir() and not any(parent.iterdir()):
            parent.rmdir()
            parent = parent.parent


def _parse_number(text: Any) -> int | float | None:
    if isinstance(text, bool):
        return None
    if isinstance(text, (int, float)):
        return text
    if not isinstance(text, str):
        return None
    try:
        return int(text.strip(), 0)
    except ValueError:
        pass
    try:
        return float(text.strip())
    except ValueError:
        return None


def check_expectations(
    events: list[dict[str, Any]], checks: list[tuple[str, str]]
) -> list[dict[str, Any]]:
    """Evaluate `[expect]` entries against the probe events.

    A key is `<event>.<field>` or `<event>.<type>.<field>`; it selects the first event with
    that `event` name (and that `type` value). The fields `min_count` and `max_count` compare
    the number of matching events instead. Numbers compare as numbers (hex allowed), other values as
    case-insensitive text."""
    results: list[dict[str, Any]] = []
    for key, expected in checks:
        parts = key.split(".")
        if len(parts) < 2:
            results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                            "detail": "key needs <event>.<field>"})
            continue
        name, field = parts[0], parts[-1]
        type_filter = ".".join(parts[1:-1]) or None
        matching = [
            ev for ev in events
            if ev.get("event") == name and (type_filter is None or ev.get("type") == type_filter)
        ]
        if field in ("min_count", "max_count"):
            want = _parse_number(expected)
            if want is None:
                ok = False
            elif field == "min_count":
                ok = len(matching) >= want
            else:
                ok = len(matching) <= want
            results.append({"key": key, "expected": expected, "observed": len(matching), "ok": ok})
            continue
        if not matching:
            results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                            "detail": "no matching event"})
            continue
        observed = matching[0].get(field)
        want_num = _parse_number(expected)
        got_num = _parse_number(observed)
        if want_num is not None and got_num is not None:
            ok = want_num == got_num
        else:
            ok = str(observed).lower() == expected.lower()
        results.append({"key": key, "expected": expected, "observed": observed, "ok": ok})
    return results


def file_digest(path: Path) -> str | None:
    if not path.is_file():
        return None
    return hashlib.sha256(path.read_bytes()).hexdigest()[:16]


def ensure_data_junction(staging_data: Path, target_data: Path) -> None:
    if not target_data.is_dir():
        raise FileNotFoundError(f"Repo DATA directory not found: {target_data}")

    if staging_data.exists():
        # Check if already pointing to target_data
        try:
            if os.path.realpath(str(staging_data)).lower() == os.path.realpath(str(target_data)).lower():
                return
        except OSError:
            pass
        # Remove stale junction/directory
        if staging_data.is_symlink() or os.path.isdir(staging_data):
            subprocess.run(
                ["cmd.exe", "/d", "/c", "rmdir", str(staging_data)],
                check=True,
                capture_output=True,
                text=True,
            )

    res = subprocess.run(
        ["cmd.exe", "/d", "/c", "mklink", "/J", str(staging_data), str(target_data)],
        capture_output=True,
        text=True,
        check=False,
    )
    if res.returncode != 0 or not staging_data.exists():
        raise RuntimeError(
            f"Failed to create DATA directory junction ({staging_data} -> {target_data}): "
            f"{res.stdout}\n{res.stderr}"
        )


def patch_dacom_ini(src_text: str) -> str:
    lines = src_text.splitlines()
    out: list[str] = []
    cur_section = ""
    has_probe_dll = False
    has_lockable = False
    last_lib_idx = -1

    def flush_section_tail(sec: str) -> None:
        nonlocal has_probe_dll, has_lockable
        if sec == "libraries" and not has_probe_dll:
            insert_at = last_lib_idx + 1 if last_lib_idx >= 0 else len(out)
            out.insert(insert_at, "fl_probe.dll")
            has_probe_dll = True
        elif sec == "renderpipeline" and not has_lockable:
            out.append("LOCKABLE_BACKBUFFER = true")
            has_lockable = True

    for raw_line in lines:
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            flush_section_tail(cur_section)
            cur_section = stripped[1:-1].strip().lower()
            out.append(raw_line)
            last_lib_idx = len(out) - 1
            continue

        if cur_section == "libraries":
            if stripped.lower() == "fl_probe.dll":
                has_probe_dll = True
            out.append(raw_line)
            if stripped and not stripped.startswith(";"):
                last_lib_idx = len(out) - 1
            continue

        if cur_section == "renderpipeline":
            key_part = stripped.split("=", 1)[0].strip().lower() if "=" in stripped else ""
            if key_part == "lockable_backbuffer" and not stripped.startswith(";"):
                out.append("LOCKABLE_BACKBUFFER = true")
                has_lockable = True
                continue

        out.append(raw_line)

    flush_section_tail(cur_section)
    return "\r\n".join(out) + "\r\n"


def patch_freelancer_ini(src_text: str, login_char: str | None) -> str:
    lines = src_text.splitlines()
    out: list[str] = []
    cur_section = ""
    skip_login = False

    for raw_line in lines:
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            cur_section = stripped[1:-1].strip().lower()
            if cur_section == "login":
                skip_login = True
                continue
            skip_login = False
            out.append(raw_line)
            continue

        if skip_login:
            continue

        if cur_section == "startup":
            key_part = stripped.split("=", 1)[0].strip().lower() if "=" in stripped else ""
            if key_part == "movie_file" and not stripped.startswith(";"):
                out.append(f"; {raw_line}")
                continue

        out.append(raw_line)

    out.append("")
    out.append("[Developer]")
    out.append("run_when_inactive = true")

    if login_char:
        out.append("")
        out.append("[Login]")
        out.append("name = SinglePlayer")
        out.append(f"char = {login_char}")

    return "\r\n".join(out) + "\r\n"


def copy_if_newer(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.is_file():
        src_st = src.stat()
        dst_st = dst.stat()
        if dst_st.st_size == src_st.st_size and int(dst_st.st_mtime) == int(src_st.st_mtime):
            return
    shutil.copy2(src, dst)


def prepare_staging(probe_dll: Path, login_char: str | None, repo_bin: Path) -> Path:
    if not (repo_bin / "freelancer.exe").is_file():
        raise FileNotFoundError(f"Game binaries folder has no freelancer.exe: {repo_bin}")
    STAGING_DIR.mkdir(parents=True, exist_ok=True)
    ensure_data_junction(STAGING_DIR / "DATA", REPO_ROOT / "DATA")

    for root_file in ("EBUEula.dll", "EULA.RTF"):
        src = REPO_ROOT / root_file
        if not src.is_file():
            raise FileNotFoundError(f"Required root file missing: {src}")
        copy_if_newer(src, STAGING_DIR / root_file)

    exe_gundll = REPO_ROOT / "EXE" / "gundll.dll"
    if exe_gundll.is_file():
        copy_if_newer(exe_gundll, STAGING_DIR / "EXE" / "gundll.dll")

    staging_bin = STAGING_DIR / "bin"
    staging_bin.mkdir(parents=True, exist_ok=True)

    # A change of the source folder copies every file, so two builds whose files share size
    # and time stamp cannot mix.
    source_marker = staging_bin / ".bin_source"
    source_text = str(repo_bin.resolve())
    same_source = source_marker.is_file() and source_marker.read_text(encoding="utf-8") == source_text

    runtime_suffixes = {".exe", ".dll", ".pdb"}
    runtime_exact = {"flconfigdatabase.txt", "newplayer.fl", "mpnewcharacter.fl"}
    for entry in repo_bin.iterdir():
        if not entry.is_file():
            continue
        low = entry.name.lower()
        if entry.suffix.lower() in runtime_suffixes or low in runtime_exact:
            if same_source:
                copy_if_newer(entry, staging_bin / entry.name)
            else:
                shutil.copy2(entry, staging_bin / entry.name)
    source_marker.write_text(source_text, encoding="utf-8")

    shutil.copy2(probe_dll, staging_bin / "fl_probe.dll")

    dacom_src = (repo_bin / "DACOM.INI").read_text(encoding="latin1")
    (staging_bin / "DACOM.INI").write_text(patch_dacom_ini(dacom_src), encoding="latin1")

    fl_ini_src = (repo_bin / "freelancer.ini").read_text(encoding="latin1")
    (staging_bin / "freelancer.ini").write_text(
        patch_freelancer_ini(fl_ini_src, login_char), encoding="latin1"
    )

    return staging_bin


def verify_png_file(path: Path, min_bytes: int = 1024) -> None:
    if not path.is_file():
        raise FileNotFoundError(f"Expected screenshot file missing: {path}")
    data = path.read_bytes()
    if len(data) < min_bytes:
        raise RuntimeError(f"Screenshot file suspiciously small ({len(data)} bytes): {path}")
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise RuntimeError(f"File is not a valid PNG signature: {path}")


def verify_jpeg_file(path: Path, min_bytes: int = 64) -> None:
    if not path.is_file():
        raise FileNotFoundError(f"Expected JPEG file missing: {path}")
    data = path.read_bytes()
    if len(data) < min_bytes:
        raise RuntimeError(f"JPEG file suspiciously small ({len(data)} bytes): {path}")
    if data[:3] != b"\xff\xd8\xff":
        raise RuntimeError(f"File is not a valid JPEG signature: {path}")


def verify_mp4_file(path: Path) -> None:
    if not path.is_file():
        raise FileNotFoundError(f"Expected video file missing: {path}")
    data = path.read_bytes()
    if len(data) < 4096:
        raise RuntimeError(f"Video file suspiciously small ({len(data)} bytes): {path}")
    if len(data) < 12 or data[4:8] != b"ftyp":
        raise RuntimeError(f"File is not a valid MP4 (missing ftyp box): {path}")


def _find_absolute_paths_in_json(obj: Any, path_prefix: str = "$") -> list[str]:
    hits: list[str] = []
    if isinstance(obj, str):
        if (
            re.match(r"^[A-Za-z]:[/\\]", obj)
            or obj.startswith("\\\\")
            or obj.startswith("/")
        ):
            hits.append(f"{path_prefix}={obj!r}")
    elif isinstance(obj, list):
        for idx, item in enumerate(obj):
            hits.extend(_find_absolute_paths_in_json(item, f"{path_prefix}[{idx}]"))
    elif isinstance(obj, dict):
        for key, val in obj.items():
            hits.extend(_find_absolute_paths_in_json(val, f"{path_prefix}.{key}"))
    return hits


def _resolve_bundle_asset(bundle_dir: Path, rel_path: str) -> Path:
    if not isinstance(rel_path, str) or not rel_path:
        raise RuntimeError(f"Invalid empty asset path in frame.json: {rel_path!r}")
    p = Path(rel_path)
    if p.is_absolute():
        raise RuntimeError(f"Absolute asset path not allowed in frame.json: {rel_path!r}")
    resolved_bundle = bundle_dir.resolve()
    resolved_asset = (resolved_bundle / p).resolve()
    try:
        resolved_asset.relative_to(resolved_bundle)
    except ValueError as exc:
        raise RuntimeError(f"Asset path escapes bundle directory: {rel_path!r}") from exc
    if not resolved_asset.is_file():
        raise FileNotFoundError(f"Referenced asset missing in bundle: {resolved_asset}")
    return resolved_asset


def verify_frame_dissect_bundle(bundle_dir: Path) -> dict[str, Any]:
    bundle_root = bundle_dir.resolve()
    frame_json_path = bundle_root / "frame.json"
    if not frame_json_path.is_file():
        raise FileNotFoundError(f"Missing frame.json in bundle: {frame_json_path}")

    data = json.loads(frame_json_path.read_text(encoding="utf-8"))
    if data.get("schemaVersion") != 1:
        raise RuntimeError(f"Unexpected frame.json schemaVersion: {data.get('schemaVersion')!r}")
    if data.get("kind") != "fl-frame-capture":
        raise RuntimeError(f"Unexpected frame.json kind: {data.get('kind')!r}")

    abs_hits = _find_absolute_paths_in_json(data)
    if abs_hits:
        raise RuntimeError(f"Absolute host paths found in frame.json: {abs_hits[:5]}")

    cap = data.get("capture")
    stages = data.get("stages")
    draws = data.get("draws")
    if not isinstance(cap, dict) or not isinstance(stages, list) or not isinstance(draws, list):
        raise RuntimeError("frame.json missing capture, stages, or draws")

    draw_count = cap.get("drawCount")
    stage_count = cap.get("stageCount")
    if not isinstance(draw_count, int) or draw_count <= 0 or draw_count != len(draws):
        raise RuntimeError(f"drawCount mismatch: capture={draw_count!r}, len(draws)={len(draws)}")
    if not isinstance(stage_count, int) or stage_count <= 0 or stage_count != len(stages):
        raise RuntimeError(f"stageCount mismatch: capture={stage_count!r}, len(stages)={len(stages)}")

    verify_png_file(_resolve_bundle_asset(bundle_root, cap.get("final", "")))
    if cap.get("assemblyVideo") is not None:
        verify_mp4_file(_resolve_bundle_asset(bundle_root, cap["assemblyVideo"]))

    for st in stages:
        st_img = _resolve_bundle_asset(bundle_root, st.get("image", ""))
        if st_img.suffix.lower() in (".jpg", ".jpeg"):
            verify_jpeg_file(st_img, min_bytes=1024)
        else:
            verify_png_file(st_img)
    for dr in draws:
        verify_jpeg_file(_resolve_bundle_asset(bundle_root, dr.get("thumb", "")))
        verify_png_file(_resolve_bundle_asset(bundle_root, dr.get("mask", "")), min_bytes=64)

    total_bytes = sum(f.stat().st_size for f in bundle_root.rglob("*") if f.is_file())
    if total_bytes > 8 * 1024 * 1024:
        raise RuntimeError(
            f"Frame dissect bundle exceeds 8 MB budget ({total_bytes} bytes): {bundle_root}"
        )

    try:
        display_dir = bundle_root.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        display_dir = bundle_root.name

    return {
        "dir": display_dir,
        "draw_count": draw_count,
        "stage_count": stage_count,
        "total_bytes": total_bytes,
        "total_mb": round(total_bytes / (1024.0 * 1024.0), 3),
    }


def describe_process_windows(pid: int) -> list[str]:
    """Visible top-level windows of a process with their child texts, e.g. a modal dialog that
    holds the game thread."""
    user32 = ctypes.windll.user32
    enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)

    def window_text(hwnd: int) -> str:
        buf = ctypes.create_unicode_buffer(512)
        user32.GetWindowTextW(ctypes.c_void_p(hwnd), buf, 512)
        return buf.value

    def class_name(hwnd: int) -> str:
        buf = ctypes.create_unicode_buffer(256)
        user32.GetClassNameW(ctypes.c_void_p(hwnd), buf, 256)
        return buf.value

    found: list[str] = []

    def on_top(hwnd: int, _: int) -> bool:
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(owner))
        if owner.value != pid or not user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
            return True
        texts: list[str] = []

        def on_child(child: int, _: int) -> bool:
            text = window_text(child)
            if text:
                texts.append(text)
            return True

        user32.EnumChildWindows(ctypes.c_void_p(hwnd), enum_proc(on_child), None)
        line = f"[{class_name(hwnd)}] {window_text(hwnd)!r}"
        if texts:
            line += ": " + " | ".join(texts)
        found.append(line)
        return True

    user32.EnumWindows(enum_proc(on_top), None)
    return found


def read_probe_events(log_path: Path) -> list[dict[str, Any]]:
    events: list[dict[str, Any]] = []
    if not log_path.is_file():
        return events
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if line:
            events.append(json.loads(line))
    return events


def message_box_report(log_path: Path) -> str:
    boxes = [ev for ev in read_probe_events(log_path) if ev.get("event") == "message_box"]
    if not boxes:
        return ""
    return " Message boxes the probe answered: " + "; ".join(
        f"{ev.get('caption')!r}: {ev.get('text')!r} -> {ev.get('answer')}" for ev in boxes
    )


def run_scenario(
    scenario_path: Path,
    out_dir: Path | None = None,
    force_build: bool = False,
    timeout_override: float | None = None,
    bin_dir: Path | None = None,
    expect_set: str | None = None,
    run_label: str | None = None,
    probe_overrides: list[str] | None = None,
) -> dict[str, Any]:
    scenario_path = scenario_path.resolve()
    if not scenario_path.is_file():
        raise FileNotFoundError(f"Scenario file not found: {scenario_path}")

    parsed = parse_scenario(scenario_path)
    probe_meta: dict[str, str] = parsed["probe"]
    # --set key=value: [probe] settings that replace the scenario's (runner and probe).
    overrides: list[tuple[str, str]] = []
    for item in probe_overrides or []:
        key, sep, value = item.partition("=")
        if not sep or not key.strip() or ";" in item:
            raise ValueError(f"--set needs key=value without ';': {item!r}")
        overrides.append((key.strip().lower(), value.strip()))
        probe_meta[key.strip().lower()] = value.strip()
    steps: list[dict[str, str]] = parsed["steps"]
    expect_sets: dict[str, list[tuple[str, str]]] = parsed["expect_sets"]
    if expect_set and expect_set.lower() not in expect_sets:
        raise ValueError(
            f"Scenario has no [expect.{expect_set}] section; sets: {sorted(k for k in expect_sets if k)}"
        )
    checks = list(expect_sets.get("", []))
    if expect_set:
        checks += expect_sets[expect_set.lower()]
    stage_files = resolve_stage_files(scenario_path, parsed["stage_files"])

    if bin_dir is None:
        repo_bin = REPO_ROOT / "bin"
    else:
        repo_bin = (bin_dir if bin_dir.is_absolute() else (Path.cwd() / bin_dir)).resolve()

    if out_dir is None:
        if "out_dir" in probe_meta and probe_meta["out_dir"]:
            raw_out = Path(probe_meta["out_dir"])
            out_dir = raw_out if raw_out.is_absolute() else (REPO_ROOT / raw_out)
        else:
            out_dir = DEFAULT_OUT_ROOT / scenario_path.stem
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    probe_dll = build_probe(force=force_build)

    save_file_rel = probe_meta.get("save_file", "").strip()
    char_name: str | None = None
    save_src: Path | None = None
    staged_save_name = probe_meta.get("staged_save_name", "fl_probe_pilot.fl").strip()
    if save_file_rel:
        cand = Path(save_file_rel)
        save_src = cand if cand.is_absolute() else (scenario_path.parent / cand).resolve()
        if not save_src.is_file():
            raise FileNotFoundError(f"Scenario save_file not found: {save_src}")
        if not staged_save_name.lower().startswith("fl_probe_") or not staged_save_name.lower().endswith(".fl"):
            raise ValueError(
                f"staged_save_name must start with 'fl_probe_' and end with '.fl': {staged_save_name}"
            )
        char_name = probe_meta.get("char_name", "fl_probe_pilot").strip()

    staging_bin = prepare_staging(probe_dll, char_name, repo_bin)
    freelancer_exe = staging_bin / "freelancer.exe"
    if not freelancer_exe.is_file():
        raise FileNotFoundError(f"Staged freelancer.exe missing: {freelancer_exe}")

    log_dir = DEFAULT_OUT_ROOT / scenario_path.stem
    log_dir.mkdir(parents=True, exist_ok=True)
    file_stem = scenario_path.stem if not run_label else f"{scenario_path.stem}.{run_label}"
    log_path = log_dir / f"{file_stem}.log.jsonl"
    trace_path = log_dir / f"{file_stem}.trace.jsonl"
    for stale in (log_path, trace_path):
        if stale.exists():
            stale.unlink()

    user_fl_dir = get_user_freelancer_dir()
    sp_dir = user_fl_dir / "Accts" / "SinglePlayer"
    perf_path = user_fl_dir / "PerfOptions.ini"
    autosave_path = sp_dir / "AutoSave.fl"

    perf_backup: bytes | None = perf_path.read_bytes() if perf_path.is_file() else None
    autosave_backup: bytes | None = autosave_path.read_bytes() if autosave_path.is_file() else None
    staged_save_path: Path | None = None

    max_seconds = float(probe_meta.get("max_seconds", "35"))
    if max_seconds > MAX_RUN_SECONDS:
        raise ValueError(f"max_seconds {max_seconds} exceeds the {MAX_RUN_SECONDS:.0f} s ceiling")
    hard_timeout = (
        timeout_override
        if timeout_override is not None
        else min(max(max_seconds + 15.0, 20.0), MAX_RUN_SECONDS + 15.0)
    )

    try:
        scenario_rel = scenario_path.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        scenario_rel = scenario_path.name

    env = os.environ.copy()
    env["FL_PROBE_SCENARIO"] = str(scenario_path)
    env["FL_PROBE_SCENARIO_REL"] = scenario_rel
    env["FL_PROBE_LOG"] = str(log_path)
    env["FL_PROBE_TRACE"] = str(trace_path)
    env["FL_PROBE_SET"] = ";".join(f"{k}={v}" for k, v in overrides)
    env["FL_PROBE_OUT_DIR"] = str(out_dir)

    t0 = time.monotonic()
    returncode: int | None = None
    timed_out = False
    windows_at_timeout: list[str] = []
    staged_extra: list[Path] = []

    try:
        for src, dst in stage_files:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            staged_extra.append(dst)

        if save_src is not None:
            sp_dir.mkdir(parents=True, exist_ok=True)
            staged_save_path = sp_dir / staged_save_name
            shutil.copy2(save_src, staged_save_path)

        proc = subprocess.Popen(
            [str(freelancer_exe), "-w"],
            cwd=str(staging_bin),
            env=env,
        )
        try:
            returncode = proc.wait(timeout=hard_timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            try:
                windows_at_timeout = describe_process_windows(proc.pid)
            except OSError:
                windows_at_timeout = []
            proc.kill()
            proc.wait(timeout=5)
    finally:
        remove_staged_files(staged_extra)

        if staged_save_path is not None and staged_save_path.exists():
            staged_save_path.unlink()

        if perf_backup is not None:
            perf_path.parent.mkdir(parents=True, exist_ok=True)
            perf_path.write_bytes(perf_backup)
        elif perf_path.exists():
            perf_path.unlink()

        if autosave_backup is not None:
            autosave_path.parent.mkdir(parents=True, exist_ok=True)
            autosave_path.write_bytes(autosave_backup)

    elapsed = time.monotonic() - t0

    if timed_out:
        windows_text = (
            " Windows of the game at the timeout: " + "; ".join(windows_at_timeout)
            if windows_at_timeout
            else ""
        )
        raise RuntimeError(
            f"freelancer.exe exceeded hard timeout ({hard_timeout:.1f}s) and was killed."
            f"{windows_text}{message_box_report(log_path)} Log: {log_path}"
        )
    if returncode != 0:
        raise RuntimeError(
            f"freelancer.exe exited with non-zero code {returncode}."
            f"{message_box_report(log_path)} Log: {log_path}"
        )
    if not log_path.is_file():
        raise RuntimeError(f"Probe log was not written: {log_path}")

    events = read_probe_events(log_path)
    render_device = next((ev for ev in events if ev.get("event") == "render_device"), None)

    # Picture steps that could not run because the session has no D3D9 display adapter: a
    # screenshot step with `optional = true` is skipped, any other such step fails the run.
    picture_events = {"screenshot", "frame_dissect", "video_start"}
    unavailable = [
        ev for ev in events
        if ev.get("event") in picture_events and ev.get("error") == "no_display_adapter"
    ]
    optional_steps = {
        st.get("_section", "")[len("step_"):]
        for st in steps
        if st.get("action", "").lower() == "screenshot" and st.get("optional", "").lower() == "true"
    }
    skipped_pictures = [ev for ev in unavailable if str(ev.get("step")) in optional_steps]
    blocking = [ev for ev in unavailable if str(ev.get("step")) not in optional_steps]
    if blocking:
        names = ", ".join(f"{ev['event']} step {ev.get('step')}" for ev in blocking)
        raise RuntimeError(
            f"{names} cannot run: {blocking[0].get('detail')}. Run the scenario in a session with "
            f"a display (an interactive or connected remote session), or mark screenshot steps "
            f"that only document the run with optional = true. Log: {log_path}"
        )
    skipped_steps = {ev.get("step") for ev in skipped_pictures}

    event_types = {ev.get("event") for ev in events}
    if "watchdog_timeout" in event_types:
        raise RuntimeError(f"Probe hit internal watchdog timeout. Log: {log_path}")
    for required in ("dll_attach", "vtable_hooked", "create_buffers", "first_3d_scene_frame", "quit_requested"):
        if required not in event_types:
            raise RuntimeError(f"Missing expected probe event '{required}' in {log_path}")

    expected_shots = [st for st in steps if st.get("action", "").lower() == "screenshot"]
    logged_shots = [ev for ev in events if ev.get("event") == "screenshot"]
    if len(logged_shots) != len(expected_shots):
        raise RuntimeError(
            f"Expected {len(expected_shots)} screenshot events, got {len(logged_shots)} in {log_path}"
        )

    for shot in logged_shots:
        if shot.get("step") in skipped_steps:
            continue
        if not shot.get("ok"):
            raise RuntimeError(f"Screenshot failed in probe log: {shot}")
        if int(shot.get("non_black_pixels", 0)) <= 0:
            raise RuntimeError(f"Screenshot is completely black: {shot}")
        verify_png_file(Path(shot["path"]))

    expected_videos = [st for st in steps if st.get("action", "").lower() == "video_start"]
    logged_video_starts = [ev for ev in events if ev.get("event") == "video_start"]
    logged_video_stops = [ev for ev in events if ev.get("event") == "video_stop"]
    if len(logged_video_starts) != len(expected_videos):
        raise RuntimeError(
            f"Expected {len(expected_videos)} video_start events, got {len(logged_video_starts)} in {log_path}"
        )
    if len(logged_video_stops) < len(expected_videos):
        raise RuntimeError(
            f"Expected at least {len(expected_videos)} video_stop events, got {len(logged_video_stops)} in {log_path}"
        )
    for vst in logged_video_starts:
        if not vst.get("ok"):
            raise RuntimeError(f"video_start failed in probe log: {vst}")
    for vsp in logged_video_stops:
        if not vsp.get("ok"):
            raise RuntimeError(f"video_stop failed in probe log: {vsp}")
        if int(vsp.get("frames_written", 0)) <= 0:
            raise RuntimeError(f"Video has zero frames written: {vsp}")
        verify_mp4_file(Path(vsp["path"]))

    expected_dissects = [st for st in steps if st.get("action", "").lower() == "frame_dissect"]
    logged_dissects = [ev for ev in events if ev.get("event") == "frame_dissect"]
    if len(logged_dissects) != len(expected_dissects):
        raise RuntimeError(
            f"Expected {len(expected_dissects)} frame_dissect events, got {len(logged_dissects)} in {log_path}"
        )
    dissect_summaries: list[dict[str, Any]] = []
    for st, ev in zip(expected_dissects, logged_dissects):
        if not ev.get("ok"):
            raise RuntimeError(f"frame_dissect failed in probe log: {ev}")
        raw_p = st.get("path", "").strip()
        bundle_dir = out_dir if raw_p in ("", ".") else (Path(raw_p) if Path(raw_p).is_absolute() else (out_dir / raw_p))
        dissect_summaries.append(verify_frame_dissect_bundle(bundle_dir))

    if staged_save_path is not None and staged_save_path.exists():
        raise RuntimeError(f"Staged save cleanup failed; still exists: {staged_save_path}")
    leftover = [str(p) for p in staged_extra if p.exists()]
    if leftover:
        raise RuntimeError(f"Staged file cleanup failed; still exist: {leftover}")

    wait_timeouts = [ev for ev in events if ev.get("event") == "wait_event_timeout"]
    expect_results = check_expectations(events, checks)
    controls_missing = [ev for ev in events if ev.get("event") == "control_not_found"]
    passed = not wait_timeouts and not controls_missing and all(r["ok"] for r in expect_results)
    traced = [ev for ev in events if ev.get("event") in GAME_EVENTS_IN_SUMMARY]

    try:
        bin_display = repo_bin.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        bin_display = str(repo_bin)

    clock = next((ev for ev in events if ev.get("event") == "virtual_clock"), None)
    srand_calls = [ev for ev in events if ev.get("event") == "srand"]
    trace_summary: dict[str, Any] | None = None
    if trace_path.is_file():
        trace_events = read_probe_events(trace_path)
        kinds: dict[str, int] = {}
        for ev in trace_events:
            kinds[ev.get("event", "?")] = kinds.get(ev.get("event", "?"), 0) + 1
        trace_summary = {"path": str(trace_path), "lines": len(trace_events), "events": kinds}

    return {
        "scenario": scenario_rel,
        "overrides": [f"{k}={v}" for k, v in overrides],
        "log": str(log_path),
        "trace": trace_summary,
        "virtual_clock": (
            {k: clock.get(k) for k in ("enabled", "fps", "paced", "seed_fixed", "seed")}
            if clock else None
        ),
        "srand": [{k: ev.get(k) for k in ("frame", "module", "requested", "applied")}
                  for ev in srand_calls],
        "bin": bin_display,
        "content_dll_sha256": file_digest(repo_bin / "Content.dll"),
        "elapsed_s": round(elapsed, 3),
        "exit_code": returncode,
        "render_device": render_device.get("mode") if render_device else None,
        "skipped_screenshots": [
            {"step": ev.get("step"), "path": ev.get("path"), "reason": ev.get("detail")}
            for ev in skipped_pictures
        ],
        "message_boxes": [ev for ev in events if ev.get("event") == "message_box"],
        "screenshots": [ev for ev in logged_shots if ev.get("step") not in skipped_steps],
        "videos": logged_video_stops,
        "frame_dissects": dissect_summaries,
        "events_count": len(events),
        "game_events": traced,
        "wait_event_timeouts": wait_timeouts,
        "controls_not_found": controls_missing,
        "expect_set": expect_set or "",
        "expect": expect_results,
        "passed": passed,
    }


def _first_difference_path(a: Any, b: Any, path: str = "") -> str | None:
    """The path of the first value that differs between two parsed JSON values."""
    if isinstance(a, dict) and isinstance(b, dict):
        for key in list(a.keys()) + [k for k in b.keys() if k not in a]:
            if key not in a or key not in b:
                return f"{path}.{key}"
            sub = _first_difference_path(a[key], b[key], f"{path}.{key}")
            if sub is not None:
                return sub
        return None
    if isinstance(a, list) and isinstance(b, list):
        # Objects with an "id" (state samples) are matched by id, so a missing ship is named.
        if all(isinstance(x, dict) and "id" in x for x in a + b):
            ids_a = [x["id"] for x in a]
            ids_b = [x["id"] for x in b]
            if ids_a != ids_b:
                only_a = [i for i in ids_a if i not in ids_b]
                only_b = [i for i in ids_b if i not in ids_a]
                return f"{path}[ids: only in A {only_a}, only in B {only_b}]"
            for x, y in zip(a, b):
                sub = _first_difference_path(x, y, f"{path}[id {x['id']}]")
                if sub is not None:
                    return sub
            return None
        for i, (x, y) in enumerate(zip(a, b)):
            sub = _first_difference_path(x, y, f"{path}[{i}]")
            if sub is not None:
                return sub
        return None if len(a) == len(b) else f"{path}[length {len(a)} vs {len(b)}]"
    return None if a == b else (path or "$")


def _numbers_close(a: Any, b: Any, tol: float) -> bool:
    if isinstance(a, bool) or isinstance(b, bool):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return abs(a - b) <= tol
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(_numbers_close(x, y, tol) for x, y in zip(a, b))
    return a == b


def _state_objects_close(a: dict[str, Any], b: dict[str, Any], tol: dict[str, float]) -> str | None:
    objs_a = {o["id"]: o for o in a.get("objs", [])}
    objs_b = {o["id"]: o for o in b.get("objs", [])}
    if set(objs_a) != set(objs_b):
        return (f"objs[ids: only in A {sorted(set(objs_a) - set(objs_b))}, "
                f"only in B {sorted(set(objs_b) - set(objs_a))}]")
    field_tol = {"pos": tol["pos"], "vel": tol["vel"], "rot": tol["rot"], "hull": tol["hull"],
                 "shield": tol["hull"]}
    for oid in sorted(objs_a):
        for field, value in objs_a[oid].items():
            other = objs_b[oid].get(field)
            if field == "rot" and value is not None and other is not None:
                if _rotation_angle(value, other) > tol["rot"]:
                    return f"objs[id {oid}].rot"
                continue
            if not _numbers_close(value, other, field_tol.get(field, 0.0)):
                return f"objs[id {oid}].{field}"
    return None


def _euler_matrix(rot: list[float]) -> list[list[float]]:
    """Rz(roll) * Ry(yaw) * Rx(pitch) for a trace `rot` of [pitch, yaw, roll] in degrees."""
    px, py, pz = (math.radians(v) for v in rot)
    cx, sx = math.cos(px), math.sin(px)
    cy, sy = math.cos(py), math.sin(py)
    cz, sz = math.cos(pz), math.sin(pz)
    return [
        [cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx],
        [sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx],
        [-sy, cy * sx, cy * cx],
    ]


def _rotation_angle(rot_a: list[float], rot_b: list[float]) -> float:
    """Angle in degrees between two orientations; equal rotations with other Euler angles give 0."""
    ma = _euler_matrix(rot_a)
    mb = _euler_matrix(rot_b)
    trace = sum(ma[k][i] * mb[k][i] for i in range(3) for k in range(3))
    return math.degrees(math.acos(max(-1.0, min(1.0, (trace - 1.0) / 2.0))))


DEFAULT_TOLERANCE = {"frames": 0.0, "pos": 0.0, "vel": 0.0, "rot": 0.0, "hull": 0.0}


def parse_tolerance(text: str | None) -> dict[str, float] | None:
    """`frames=30,pos=50,vel=5,rot=5,hull=1` -> tolerance dict; None for exact comparison."""
    if not text:
        return None
    tol = dict(DEFAULT_TOLERANCE)
    for part in text.split(","):
        if not part.strip():
            continue
        key, _, value = part.partition("=")
        key = key.strip().lower()
        if key not in tol:
            raise ValueError(f"Unknown tolerance {key!r}; known: {sorted(tol)}")
        tol[key] = float(value)
    return tol


def compare_traces(
    path_a: Path,
    path_b: Path,
    tolerance: dict[str, float] | None = None,
    ignore_events: set[str] | None = None,
) -> dict[str, Any]:
    """Compare two gameplay traces.

    Exact (no tolerance): every line must be equal, frame numbers included. With a tolerance,
    each event kind is compared as its own sequence (so interleaving may differ): the fields
    must be equal except `f`, `t` and `frame`, whose frame numbers may differ by `frames`; the
    `state` samples are paired in order and their objects compared within `pos` (metres per
    axis), `vel`, `rot` (degrees) and `hull` (hull and shield points)."""
    ignore_events = set(ignore_events or ())
    lines_a = [ev for ev in read_probe_events(path_a) if ev.get("event") not in ignore_events]
    lines_b = [ev for ev in read_probe_events(path_b) if ev.get("event") not in ignore_events]
    result: dict[str, Any] = {
        "a": str(path_a),
        "b": str(path_b),
        "lines_a": len(lines_a),
        "lines_b": len(lines_b),
        "mode": "exact" if tolerance is None else "tolerance",
        "tolerance": tolerance,
    }

    def differ(index_a: int | None, index_b: int | None, detail: str) -> dict[str, Any]:
        ev_a = lines_a[index_a] if index_a is not None and index_a < len(lines_a) else None
        ev_b = lines_b[index_b] if index_b is not None and index_b < len(lines_b) else None
        result.update({
            "same": False,
            "detail": detail,
            "line_a": None if index_a is None else index_a + 1,
            "line_b": None if index_b is None else index_b + 1,
            "a_event": ev_a,
            "b_event": ev_b,
        })
        return result

    if tolerance is None:
        for i, (ev_a, ev_b) in enumerate(zip(lines_a, lines_b)):
            if ev_a != ev_b:
                return differ(i, i, f"first different field: {_first_difference_path(ev_a, ev_b)}")
        if len(lines_a) != len(lines_b):
            n = min(len(lines_a), len(lines_b))
            return differ(n, n, f"one trace ends at line {n}")
        result["same"] = True
        return result

    # Tolerance mode: per event kind, in order.
    def by_kind(lines: list[dict[str, Any]]) -> dict[str, list[int]]:
        kinds: dict[str, list[int]] = {}
        for idx, ev in enumerate(lines):
            kinds.setdefault(ev.get("event", "?"), []).append(idx)
        return kinds

    kinds_a = by_kind(lines_a)
    kinds_b = by_kind(lines_b)
    first: tuple[int, int | None, int | None, str] | None = None
    for kind in sorted(set(kinds_a) | set(kinds_b)):
        seq_a = kinds_a.get(kind, [])
        seq_b = kinds_b.get(kind, [])
        problem: tuple[int | None, int | None, str] | None = None
        for ia, ib in zip(seq_a, seq_b):
            ev_a, ev_b = lines_a[ia], lines_b[ib]
            if abs(ev_a.get("f", 0) - ev_b.get("f", 0)) > tolerance["frames"]:
                problem = (ia, ib, f"{kind}: frame {ev_a.get('f')} vs {ev_b.get('f')}")
                break
            rest_a = {k: v for k, v in ev_a.items() if k not in ("f", "t", "frame", "objs", "rand")}
            rest_b = {k: v for k, v in ev_b.items() if k not in ("f", "t", "frame", "objs", "rand")}
            if rest_a != rest_b:
                problem = (ia, ib, f"{kind}: field {_first_difference_path(rest_a, rest_b)}")
                break
            if kind == "state":
                bad = _state_objects_close(ev_a, ev_b, tolerance)
                if bad:
                    problem = (ia, ib, f"state: {bad} beyond tolerance")
                    break
        if problem is None and len(seq_a) != len(seq_b):
            n = min(len(seq_a), len(seq_b))
            problem = (seq_a[n] if n < len(seq_a) else None, seq_b[n] if n < len(seq_b) else None,
                       f"{kind}: {len(seq_a)} events in A, {len(seq_b)} in B")
        if problem is not None:
            order = min(x for x in (problem[0], problem[1]) if x is not None)
            if first is None or order < first[0]:
                first = (order, problem[0], problem[1], problem[2])
    if first is not None:
        return differ(first[1], first[2], first[3])
    result["same"] = True
    return result


def format_comparison(cmp: dict[str, Any]) -> str:
    if cmp.get("same"):
        return f"same ({cmp['mode']}, {cmp['lines_a']} trace lines)"
    out = [
        f"differ ({cmp['mode']}): {cmp['detail']}",
        f"  A line {cmp.get('line_a')}: {json.dumps(cmp.get('a_event'))}",
        f"  B line {cmp.get('line_b')}: {json.dumps(cmp.get('b_event'))}",
        f"  A: {cmp['a']}",
        f"  B: {cmp['b']}",
    ]
    return "\n".join(out)


def run_for_trace(scenario: Path, bin_dir: Path | None, label: str, expect_set: str | None,
                  force_build: bool = False, overrides: list[str] | None = None) -> dict[str, Any]:
    summary = run_scenario(
        scenario_path=scenario,
        force_build=force_build,
        bin_dir=bin_dir,
        expect_set=expect_set,
        run_label=label,
        probe_overrides=overrides,
    )
    if not summary.get("trace"):
        raise RuntimeError(f"Run {label} wrote no trace: the scenario needs [probe] trace = true")
    return summary


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="python -m tools.harnesses.fl_probe",
        description="Build and run automated Freelancer in-game probe scenarios.",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_build = sub.add_parser("build", help="Compile fl_probe.dll (32-bit x86).")
    p_build.add_argument("--force", action="store_true", help="Rebuild even if up to date.")

    p_run = sub.add_parser("run", help="Stage and execute a scenario .ini against freelancer.exe -w.")
    p_run.add_argument("scenario", type=Path, help="Path to scenario .ini file.")
    p_run.add_argument("--out-dir", type=Path, default=None, help="Output directory for logs and screenshots.")
    p_run.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_run.add_argument("--timeout", type=float, default=None, help="Hard process timeout in seconds.")
    p_run.add_argument(
        "--bin",
        type=Path,
        default=None,
        help="Folder the game binaries are staged from (default: <repo>/bin).",
    )
    p_run.add_argument(
        "--expect",
        default=None,
        help="Name of an [expect.<name>] section checked in addition to [expect].",
    )
    p_run.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                       help="[probe] setting that replaces the scenario's, e.g. virtual_clock=0 (repeatable).")

    tolerance_help = (
        "Compare within tolerances instead of exactly, e.g. frames=30,pos=50,vel=5,rot=5,hull=1."
    )
    p_cmp = sub.add_parser(
        "compare",
        help="Run a scenario on two binary folders and compare the gameplay traces.",
    )
    p_cmp.add_argument("scenario", type=Path, help="Path to scenario .ini file (with trace = true).")
    p_cmp.add_argument("--bin", type=Path, action="append", required=True,
                       help="Binary folder; give it twice (A, then B).")
    p_cmp.add_argument("--expect", default=None, help="[expect.<name>] set applied to both runs.")
    p_cmp.add_argument("--tolerance", default=None, help=tolerance_help)
    p_cmp.add_argument("--ignore-event", action="append", default=[],
                       help="Trace event kind left out of the comparison (repeatable).")
    p_cmp.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_cmp.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                       help="[probe] setting that replaces the scenario's, e.g. virtual_clock=0 (repeatable).")

    p_rep = sub.add_parser(
        "repeat",
        help="Run a scenario several times on one binary folder and compare each trace with the first.",
    )
    p_rep.add_argument("scenario", type=Path, help="Path to scenario .ini file (with trace = true).")
    p_rep.add_argument("--bin", type=Path, default=None, help="Binary folder (default: <repo>/bin).")
    p_rep.add_argument("--runs", type=int, default=3, help="Number of runs (default 3).")
    p_rep.add_argument("--expect", default=None, help="[expect.<name>] set applied to every run.")
    p_rep.add_argument("--tolerance", default=None, help=tolerance_help)
    p_rep.add_argument("--ignore-event", action="append", default=[],
                       help="Trace event kind left out of the comparison (repeatable).")
    p_rep.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                       help="[probe] setting that replaces the scenario's, e.g. virtual_clock=0 (repeatable).")

    p_ct = sub.add_parser("compare-traces", help="Compare two existing trace files.")
    p_ct.add_argument("trace_a", type=Path)
    p_ct.add_argument("trace_b", type=Path)
    p_ct.add_argument("--tolerance", default=None, help=tolerance_help)
    p_ct.add_argument("--ignore-event", action="append", default=[],
                      help="Trace event kind left out of the comparison (repeatable).")

    args = parser.parse_args(argv)

    if args.command == "compare-traces":
        cmp = compare_traces(args.trace_a, args.trace_b, parse_tolerance(args.tolerance),
                             set(args.ignore_event))
        print(format_comparison(cmp))
        return 0 if cmp["same"] else 1

    if args.command == "compare":
        if len(args.bin) != 2:
            parser.error("compare needs --bin twice (A and B)")
        tolerance = parse_tolerance(args.tolerance)
        runs = []
        for label, bin_dir in (("A", args.bin[0]), ("B", args.bin[1])):
            summary = run_for_trace(args.scenario, bin_dir, label, args.expect, args.force_build,
                                    args.set)
            runs.append(summary)
            print(f"run {label}: bin {summary['bin']} (Content.dll {summary['content_dll_sha256']}), "
                  f"{summary['elapsed_s']:.1f} s, passed {summary['passed']}, "
                  f"trace {summary['trace']['lines']} lines")
        cmp = compare_traces(Path(runs[0]["trace"]["path"]), Path(runs[1]["trace"]["path"]),
                             tolerance, set(args.ignore_event))
        print(format_comparison(cmp))
        return 0 if cmp["same"] and all(r["passed"] for r in runs) else 1

    if args.command == "repeat":
        tolerance = parse_tolerance(args.tolerance)
        runs = []
        all_same = True
        for index in range(1, max(args.runs, 1) + 1):
            summary = run_for_trace(args.scenario, args.bin, f"run{index}", args.expect,
                                    overrides=args.set)
            runs.append(summary)
            line = (f"run {index}: {summary['elapsed_s']:.1f} s, passed {summary['passed']}, "
                    f"trace {summary['trace']['lines']} lines")
            if index > 1:
                cmp = compare_traces(Path(runs[0]["trace"]["path"]), Path(summary["trace"]["path"]),
                                     tolerance, set(args.ignore_event))
                all_same = all_same and cmp["same"]
                line += "\n  vs run 1: " + format_comparison(cmp).replace("\n", "\n  ")
            print(line, flush=True)
        return 0 if all_same and all(r["passed"] for r in runs) else 1

    if args.command == "build":
        dll = build_probe(force=args.force)
        print(f"Built {dll}")
        return 0

    if args.command == "run":
        summary = run_scenario(
            scenario_path=args.scenario,
            out_dir=args.out_dir,
            force_build=args.force_build,
            timeout_override=args.timeout,
            bin_dir=args.bin,
            expect_set=args.expect,
            probe_overrides=args.set,
        )
        print(json.dumps(summary, indent=2))
        return 0 if summary["passed"] else 1

    return 1


if __name__ == "__main__":
    sys.exit(main())
