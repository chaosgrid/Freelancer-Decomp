"""Build, stage, execute, and verify fl_probe scenarios against Freelancer."""

from __future__ import annotations

import argparse
import csv
import ctypes
import fnmatch
import hashlib
import json
import math
import os
import re
import shutil
import socket
import struct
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
# The only host the staged configuration may name.
LOOPBACK_HOST = "127.0.0.1"
# Exit code of a game process whose network guard could not be installed (fl_probe.cpp).
NET_GUARD_FAILED_EXIT_CODE = 0x4E47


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


def build_guard_test(force: bool = False) -> Path:
    cpp_path = PACKAGE_DIR / "net_guard_test.cpp"
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    exe_path = BUILD_DIR / "net_guard_test.exe"
    if not force and exe_path.is_file() and exe_path.stat().st_mtime >= cpp_path.stat().st_mtime:
        return exe_path
    build_cmd = BUILD_DIR / "_build_guard_test.cmd"
    build_cmd.write_text(
        "@echo off\r\n"
        f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
        "cl /nologo /std:c++17 /MD /O2 /W4 /EHsc /DWIN32 /D_CRT_SECURE_NO_WARNINGS "
        f'/Fo"{BUILD_DIR / "net_guard_test.obj"}" "{cpp_path}" /Fe"{exe_path}"\r\n',
        encoding="ascii",
    )
    res = subprocess.run(["cmd.exe", "/d", "/c", str(build_cmd)], cwd=str(BUILD_DIR),
                         capture_output=True, text=True, check=False, timeout=120)
    if res.returncode != 0 or not exe_path.is_file():
        raise RuntimeError(f"Building net_guard_test.exe failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
    return exe_path


# What net_guard_test.exe itself tries to reach; DirectPlay's own attempts (dpnet.dll and its NAT
# helper) depend on the machine's adapters and are listed, not checked.
GUARD_TEST_TARGETS = ["192.0.2.1*", "[2001:db8::1]*", "255.255.255.255:*", "239.255.42.99*",
                      "fl-probe-test.invalid"]
GUARD_TEST_CALLERS = {"net_guard_test.exe", "wsock32.dll"}


def run_net_guard_test(force_build: bool = False) -> int:
    """Runs net_guard_test.exe with fl_probe.dll and checks the probe log: the guard installed,
    every refusal of the test's own calls aimed at one of its targets, and a refused call from
    dpnet.dll (DirectPlay goes through the same hooks)."""
    probe_dll = build_probe(force=force_build)
    exe = build_guard_test(force=force_build)
    out_dir = DEFAULT_OUT_ROOT / "net_guard_test"
    out_dir.mkdir(parents=True, exist_ok=True)
    log_path = out_dir / "net_guard_test.log.jsonl"
    if log_path.exists():
        log_path.unlink()
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("FL_PROBE_")}
    env["FL_PROBE_LOG"] = str(log_path)
    res = subprocess.run([str(exe), str(probe_dll)], cwd=str(out_dir), env=env, capture_output=True,
                         text=True, check=False, timeout=180)
    print(res.stdout.rstrip())
    # The subnet broadcast address depends on this machine; the test names it in its output.
    targets = list(GUARD_TEST_TARGETS)
    for line in res.stdout.splitlines():
        match = re.match(r"sendto (\S+):\d+ \(subnet broadcast\)", line)
        if match:
            targets.append(f"{match.group(1)}:*")
    events = read_probe_events(log_path)
    local = next((ev for ev in events if ev.get("event") == "net_local_addresses"), {})
    print(f"net_local_addresses: {len(local.get('ipv4', []))} IPv4, {len(local.get('ipv6', []))} IPv6, "
          f"{len(local.get('names', []))} names")
    guard = net_guard_result(events, targets)
    entry = next((ev for ev in events if ev.get("event") == "net_guard"), {})
    methods: dict[str, int] = {}
    for fn in entry.get("functions", []):
        methods[fn["method"]] = methods.get(fn["method"], 0) + 1
    print(f"net_guard: installed {guard['installed']}, {guard['hooked']} functions in "
          f"{sorted({fn['module'] for fn in entry.get('functions', [])})} ({methods})")
    print(f"net_blocked: {guard['blocked']}")
    test_unexpected = []
    by_caller: dict[str, dict[str, int]] = {}
    for key, count in guard["destinations"].items():
        caller = key.rsplit("(", 1)[-1].rstrip(")")
        by_caller.setdefault(caller, {})[key] = count
        if caller in GUARD_TEST_CALLERS and key in guard["unexpected"]:
            test_unexpected.append(key)
    for caller in sorted(by_caller):
        print(f"  {caller}:")
        for key, count in sorted(by_caller[caller].items()):
            print(f"    {count:4d} x {key.rsplit(' (', 1)[0]}")
    binds = [ev for ev in events if ev.get("event") == "net_bind"]
    print(f"net_bind: {len(binds)} binds moved to loopback")
    if not local.get("ok"):
        print("  the own addresses could not be read")
    dpnet = "dpnet.dll" in by_caller
    ok = (res.returncode == 0 and guard["installed"] and not test_unexpected and dpnet
          and not guard["unlogged"] and bool(local.get("ok")))
    for key in test_unexpected:
        print(f"  not a test target: {key}")
    print(f"net-guard-test: {'passed' if ok else 'failed'} (test exit code {res.returncode}, "
          f"refusals from dpnet.dll {'present' if dpnet else 'missing'}). Log: {log_path}")
    return 0 if ok else 1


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
    that `event` name (and that `type` or `kind` value), or with `<event>#<n>` the n-th (counted
    from 1).
    The fields `min_count` and `max_count` compare the number of matching events instead.
    Numbers compare as numbers (hex allowed), other values as case-insensitive text."""
    results: list[dict[str, Any]] = []
    for key, expected in checks:
        parts = key.split(".")
        if len(parts) < 2:
            results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                            "detail": "key needs <event>.<field>"})
            continue
        name, field = parts[0], parts[-1]
        position = 1
        if "#" in name:
            name, _, ordinal = name.partition("#")
            position = _parse_number(ordinal)
            if not isinstance(position, int) or position < 1:
                results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                                "detail": "the ordinal after # must be 1 or more"})
                continue
        type_filter = ".".join(parts[1:-1]) or None
        matching = [
            ev for ev in events
            if ev.get("event") == name
            and (type_filter is None or type_filter in (ev.get("type"), ev.get("kind")))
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
        if len(matching) < position:
            results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                            "detail": "no matching event"})
            continue
        observed = matching[position - 1].get(field)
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


def patch_freelancer_ini(src_text: str, login_char: str | None, intro_movies: bool = False) -> str:
    """The staged freelancer.ini: [Login] replaced, the intro movies off (kept with
    intro_movies), run_when_inactive on, and [ListServer] (with its comments, which name outside
    hosts) reduced to 127.0.0.1."""
    lines = src_text.splitlines()
    out: list[str] = []
    cur_section = ""
    skip_section = False

    for raw_line in lines:
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            cur_section = stripped[1:-1].strip().lower()
            if cur_section == "login":
                skip_section = True
                continue
            skip_section = cur_section == "listserver"
            out.append(raw_line)
            if skip_section:
                out.append(f"hostname = {LOOPBACK_HOST}")
                out.append("port = 2300")
            continue

        if skip_section:
            continue

        if cur_section == "startup":
            key_part = stripped.split("=", 1)[0].strip().lower() if "=" in stripped else ""
            if key_part == "movie_file" and not stripped.startswith(";") and not intro_movies:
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


class _SocketAddress(ctypes.Structure):
    _fields_ = [("lpSockaddr", ctypes.c_void_p), ("iSockaddrLength", ctypes.c_int)]


class _UnicastAddress(ctypes.Structure):
    pass


_UnicastAddress._fields_ = [("Length", ctypes.c_ulong), ("Flags", ctypes.c_ulong),
                            ("Next", ctypes.POINTER(_UnicastAddress)), ("Address", _SocketAddress)]


class _AdapterAddresses(ctypes.Structure):
    pass


# IP_ADAPTER_ADDRESSES up to OperStatus.
_AdapterAddresses._fields_ = [
    ("Length", ctypes.c_ulong), ("IfIndex", ctypes.c_ulong), ("Next", ctypes.POINTER(_AdapterAddresses)),
    ("AdapterName", ctypes.c_char_p), ("FirstUnicastAddress", ctypes.POINTER(_UnicastAddress)),
    ("FirstAnycastAddress", ctypes.c_void_p), ("FirstMulticastAddress", ctypes.c_void_p),
    ("FirstDnsServerAddress", ctypes.c_void_p), ("DnsSuffix", ctypes.c_wchar_p),
    ("Description", ctypes.c_wchar_p), ("FriendlyName", ctypes.c_wchar_p),
    ("PhysicalAddress", ctypes.c_ubyte * 8), ("PhysicalAddressLength", ctypes.c_ulong),
    ("Flags", ctypes.c_ulong), ("Mtu", ctypes.c_ulong), ("IfType", ctypes.c_ulong),
    ("OperStatus", ctypes.c_int)]


def own_addresses() -> list[tuple[str, bool]]:
    """This machine's own unicast addresses other than loopback, as the network guard reads them
    (GetAdaptersAddresses), each with whether its adapter is up; IPv4 and IPv6 as text."""
    flags = 0x2 | 0x4 | 0x8  # GAA_FLAG_SKIP_ANYCAST, _SKIP_MULTICAST, _SKIP_DNS_SERVER
    size = ctypes.c_ulong(32 * 1024)
    for _ in range(3):
        buffer = ctypes.create_string_buffer(size.value)
        rc = ctypes.windll.iphlpapi.GetAdaptersAddresses(0, flags, None, buffer, ctypes.byref(size))
        if rc != 111:  # ERROR_BUFFER_OVERFLOW
            break
    if rc != 0:
        raise RuntimeError(f"GetAdaptersAddresses failed ({rc})")
    found: list[tuple[str, bool]] = []
    adapter = ctypes.cast(buffer, ctypes.POINTER(_AdapterAddresses))
    while adapter:
        up = adapter.contents.OperStatus == 1
        unicast = adapter.contents.FirstUnicastAddress
        while unicast:
            sockaddr = unicast.contents.Address.lpSockaddr
            family = ctypes.c_ushort.from_address(sockaddr).value
            text = ""
            if family == socket.AF_INET:
                text = socket.inet_ntop(socket.AF_INET, ctypes.string_at(sockaddr + 4, 4))
            elif family == socket.AF_INET6:
                text = socket.inet_ntop(socket.AF_INET6, ctypes.string_at(sockaddr + 8, 16))
            if text and not is_loopback_name(text) and all(text != t for t, _ in found):
                found.append((text, up))
            unicast = unicast.contents.Next
        adapter = adapter.contents.Next
    return found


def own_ipv4_for_clients() -> str:
    """The address a client on this machine connects to: the first IPv4 address of an adapter
    that is up, link-local addresses (169.254.0.0/16) excluded."""
    for text, up in own_addresses():
        if up and ":" not in text and not text.startswith("169.254."):
            return text
    raise RuntimeError("This machine has no IPv4 address besides loopback; the multiplayer client "
                       "has no address to connect to.")


_IPV4_RE = re.compile(r"(?<![\d.])(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})(?![\d.])")
_HOST_KEY_RE = re.compile(r"^[\s;]*(hostname|host|server|listserver|address|url|ip)\s*=\s*([^;\s]+)", re.I)
_DOMAIN_RE = re.compile(
    r"\b(?:[a-z0-9-]+\.)+(?:com|net|org|info|biz|io|de|uk|ru|fr|us|eu|co|gg|tv|cc|edu|gov)\b", re.I)
_URL_RE = re.compile(r"\b[a-z][a-z0-9+.-]*://", re.I)


def is_loopback_name(name: str) -> bool:
    name = name.strip().strip("[]").lower().rstrip(".")
    if name in ("localhost", "::1"):
        return True
    match = _IPV4_RE.fullmatch(name)
    return bool(match) and int(match.group(1)) == 127


def is_local_name(name: str, own: set[str]) -> bool:
    """Loopback, or one of this machine's own addresses (exact text)."""
    return is_loopback_name(name) or name.strip().strip("[]").lower() in own


def find_outside_hosts(text: str, own: set[str] | None = None) -> list[str]:
    """Everything in a configuration text that can name a host other than loopback and this
    machine's own addresses: IPv4 literals, values of host-like keys (commented ones included),
    domain names and URLs."""
    own = own or set()
    found: list[str] = []
    for number, line in enumerate(text.splitlines(), 1):
        for match in _IPV4_RE.finditer(line):
            if all(int(g) <= 255 for g in match.groups()) and not is_local_name(match.group(0), own):
                found.append(f"line {number}: {match.group(0)}")
        key = _HOST_KEY_RE.match(line)
        if key and not is_local_name(key.group(2), own):
            found.append(f"line {number}: {key.group(1)} = {key.group(2)}")
        found.extend(f"line {number}: {m.group(0)}" for m in _DOMAIN_RE.finditer(line))
        found.extend(f"line {number}: URL {line.strip()[:80]!r}" for _ in _URL_RE.finditer(line))
    return found


def check_staged_hosts(files: list[Path]) -> None:
    """Refuses to start a process while a staged configuration file names a host other than
    loopback and this machine's own addresses."""
    own = {text.lower() for text, _ in own_addresses()}
    problems: list[str] = []
    for path in files:
        if path.is_file():
            text = path.read_bytes().decode("latin1")
            problems.extend(f"{path.name} {item}" for item in find_outside_hosts(text, own))
    if problems:
        raise RuntimeError("The staged configuration names hosts other than loopback and this "
                           "machine's own addresses; nothing was started: "
                           + "; ".join(sorted(set(problems))))


def staged_config_files(staging_bin: Path) -> list[Path]:
    """The configuration files of the staged folder (.ini, .cfg). flconfigdatabase.txt holds
    display driver versions and is not part of the check."""
    suffixes = {".ini", ".cfg"}
    return sorted(p for p in staging_bin.iterdir() if p.is_file() and p.suffix.lower() in suffixes)


def split_net_allow(checks: list[tuple[str, str]], prefix: str = "") -> tuple[list[str], list[tuple[str, str]]]:
    """The patterns of `<prefix>net_blocked.allow` entries, and the other checks."""
    allow: list[str] = []
    rest: list[tuple[str, str]] = []
    for key, value in checks:
        if key == f"{prefix}net_blocked.allow":
            allow.extend(p.strip() for p in value.split(",") if p.strip())
        else:
            rest.append((key, value))
    return allow, rest


def destination_matches(dest: str, pattern: str) -> bool:
    """A `net_blocked.allow` pattern: `*` stands for any text, `?` for one character, everything
    else (brackets of IPv6 addresses included) for itself; case is ignored."""
    regex = "".join(".*" if c == "*" else "." if c == "?" else re.escape(c) for c in pattern.lower())
    return re.fullmatch(regex, dest.lower()) is not None


# Windows checks certificate revocation through WinHTTP (webio.dll, from cryptnet.dll) inside the
# game process when its certificate cache runs out: lookups of the CA's CRL and OCSP hosts. The
# guard refuses them like any other; they count as expected in every scenario.
OS_REVOCATION_CALLERS = {"webio.dll", "cryptnet.dll"}
OS_REVOCATION_HOSTS = ("crl*", "ocsp*")


def is_os_revocation_lookup(entry: dict[str, Any]) -> bool:
    """A refused lookup of a certificate revocation host by the Windows certificate code."""
    host = str(entry.get("dest", "")).split(":", 1)[0]  # a name, with or without a port
    return (str(entry.get("caller", "")).lower() in OS_REVOCATION_CALLERS
            and any(destination_matches(host, p) for p in OS_REVOCATION_HOSTS))


def net_guard_result(events: list[dict[str, Any]], allow: list[str]) -> dict[str, Any]:
    """The network guard of one process: installed, the refused attempts by destination, and
    those no `net_blocked.allow` pattern expects."""
    guard = next((ev for ev in events if ev.get("event") == "net_guard"), None)
    summary = next((ev for ev in reversed(events) if ev.get("event") == "net_guard_summary"), None)
    # The summary counts every refused attempt per destination; without it (a process that was
    # killed) the logged net_blocked lines are all there is.
    if summary is not None and "destinations" in summary:
        entries = [(d, int(d.get("count", 0))) for d in summary["destinations"]]
        count = int(summary.get("blocked", 0))
    else:
        entries = [(ev, 1) for ev in events if ev.get("event") == "net_blocked"]
        count = len(entries)
    destinations: dict[str, int] = {}
    unexpected: set[str] = set()
    for entry, times in entries:
        key = f"{entry.get('api')} {entry.get('dest')} ({entry.get('caller')})"
        destinations[key] = destinations.get(key, 0) + times
        if not is_os_revocation_lookup(entry) and not any(
            destination_matches(str(entry.get("dest", "")), p) for p in allow
        ):
            unexpected.add(key)
    installed = bool(guard and guard.get("ok"))
    unlogged = count > sum(destinations.values())
    return {
        "installed": installed,
        "hooked": guard.get("hooked") if guard else 0,
        "blocked": count,
        "destinations": destinations,
        "unexpected": sorted(unexpected),
        "unlogged": unlogged,
        "ok": installed and not unexpected and not unlogged,
    }


def copy_if_newer(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.is_file():
        src_st = src.stat()
        dst_st = dst.stat()
        if dst_st.st_size == src_st.st_size and int(dst_st.st_mtime) == int(src_st.st_mtime):
            return
    shutil.copy2(src, dst)


def prepare_staging(probe_dll: Path, login_char: str | None, repo_bin: Path, intro_movies: bool = False) -> Path:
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
        patch_freelancer_ini(fl_ini_src, login_char, intro_movies), encoding="latin1"
    )

    dacom_srv = repo_bin / "dacomsrv.ini"
    if dacom_srv.is_file():
        (staging_bin / "dacomsrv.ini").write_text(
            patch_dacom_ini(dacom_srv.read_text(encoding="latin1")), encoding="latin1")

    check_staged_hosts(staged_config_files(staging_bin))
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


# Size limit of a frame_dissect bundle: about 250 draws with 1280x720 thumbnails at JPEG quality
# 80 and their masks come to about 20 MB.
FRAME_DISSECT_MAX_BYTES = 32 * 1024 * 1024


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
    if total_bytes > FRAME_DISSECT_MAX_BYTES:
        raise RuntimeError(
            f"Frame dissect bundle exceeds the {FRAME_DISSECT_MAX_BYTES // (1024 * 1024)} MB budget "
            f"({total_bytes} bytes): {bundle_root}"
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


# A native dialog window (class #32770: a message box the probe does not answer, an assertion
# or crash dialog) of the game or the server that stays open this long ends the run.
DIALOG_POLL_SECONDS = 0.5
DIALOG_HOLD_SECONDS = 3.0


def process_dialogs(pid: int) -> list[str]:
    """The visible dialog windows (#32770) of a process, each as its title and child texts."""
    return [line for line in describe_process_windows(pid) if line.startswith("[#32770]")]


class DialogWatch:
    """Polls the dialogs of the game (and the server): the first one seen open for
    DIALOG_HOLD_SECONDS in a row is the reason to end the run."""

    def __init__(self) -> None:
        self.first_seen: dict[str, float] = {}

    def held(self, pids: list[int]) -> str | None:
        now = time.monotonic()
        seen: set[str] = set()
        for pid in pids:
            try:
                lines = process_dialogs(pid)
            except OSError:
                lines = []
            for line in lines:
                key = f"{pid}: {line}"
                seen.add(key)
                self.first_seen.setdefault(key, now)
                if now - self.first_seen[key] >= DIALOG_HOLD_SECONDS:
                    return line
        self.first_seen = {k: v for k, v in self.first_seen.items() if k in seen}
        return None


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


# ---------------------------------------------------------------------------
# Multiplayer runs: FLServer.exe and freelancer.exe on this machine, joined over 127.0.0.1
# ---------------------------------------------------------------------------

MP_DEFAULT_PORT = 2402
MP_ACCOUNT_SEED = "fl_probe_mp_account"
# Per-user folders of the two processes; created before and removed after every run.
MP_SERVER_USER_DIR = STAGING_DIR / "fl_probe_mp_server"
MP_CLIENT_USER_DIR = STAGING_DIR / "fl_probe_mp_client"
# Seconds the server gets after the client's max_seconds before its own watchdog closes it.
MP_SERVER_EXTRA_SECONDS = 120.0
MP_SERVER_READY_TIMEOUT = 180.0
MP_SERVER_CLOSE_TIMEOUT = 60.0


def md5_account_text(data: bytes) -> str:
    """CMD5Hash::AsString: the four state words of the MD5 digest as "%08x-%08x-%08x-%08x"."""
    words = struct.unpack("<4I", hashlib.md5(data).digest())
    return "-".join(f"{w:08x}" for w in words)


def mp_account() -> tuple[str, str]:
    """The fixed multiplayer account of the client: MPAccountName and MPAccountNameSig (the MD5
    of the name text), the pair CPlayerAccount::VerifyAccount accepts."""
    name = md5_account_text(MP_ACCOUNT_SEED.encode("ascii"))
    return name, md5_account_text(name.encode("ascii"))


def mp_user_data_dir(user_dir: Path) -> Path:
    """<CSIDL_PERSONAL>\\My Games\\Freelancer as the probe's SHGetFolderPathA answer gives it."""
    return user_dir / "Documents" / "My Games" / "Freelancer"


def server_config_bytes(name: str, description: str, max_players: int) -> bytes:
    """FLServer.cfg version 3 (ServerConfigDlg.cpp), field by field: InternetAccessible is 0, so
    the server does not register with a list server."""
    def wide(text: str, chars: int) -> bytes:
        raw = text.encode("utf-16-le")[: (chars - 1) * 2]
        return raw + b"\0" * (chars * 2 - len(raw))
    return (struct.pack("<i", 3) + wide(name, 0x21) + wide(description, 0x81) + wide("", 0x11)
            + struct.pack("<??i?", True, False, max_players, True))


def port_is_free(port: int) -> bool:
    for kind in (socket.SOCK_DGRAM, socket.SOCK_STREAM):
        with socket.socket(socket.AF_INET, kind) as sock:
            try:
                sock.bind((LOOPBACK_HOST, port))
            except OSError:
                return False
    return True


def running_processes(names: set[str]) -> list[tuple[str, int]]:
    """(image name, pid) of the running processes with one of the given image names."""
    res = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True,
                         check=False)
    found: list[tuple[str, int]] = []
    for row in csv.reader(res.stdout.splitlines()):
        if len(row) >= 2 and row[0].lower() in names:
            found.append((row[0], int(row[1])))
    return found


GAME_PROCESS_NAMES = {"freelancer.exe", "flserver.exe"}
SW_SHOWNOACTIVATE = 4
SW_SHOWMINNOACTIVE = 7


def no_activate_startupinfo(show: int) -> subprocess.STARTUPINFO:
    """Start information whose first ShowWindow shows the window without activating it."""
    info = subprocess.STARTUPINFO()
    info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = show
    return info


def report_other_game_processes() -> list[dict[str, Any]]:
    """Game processes running before a run (the owner's games, or a run's left over): listed and
    left alone; the runner only ever ends processes it started."""
    found = [{"name": name, "pid": pid} for name, pid in running_processes(GAME_PROCESS_NAMES)]
    if found:
        listing = ", ".join(f"{p['name']} {p['pid']}" for p in found)
        print(f"note: game processes running before the run (not touched): {listing}", file=sys.stderr)
    return found


class InputDisturber:
    """--disturb: real-looking input aimed at the game's window during a run, to show that input
    isolation keeps it out. Posted messages (mouse moves, clicks, wheel, key presses of W, A, S,
    D, Space, Escape, Enter, F1, characters) to the game window every 15 ms and sent ones (from
    this thread, so they arrive as input sent from another thread) every 150 ms. No SendInput:
    real input goes to whatever window is in front, which may be another program."""

    WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x0100, 0x0101, 0x0102
    WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP = 0x0200, 0x0201, 0x0202
    WM_RBUTTONDOWN, WM_RBUTTONUP, WM_MOUSEWHEEL = 0x0204, 0x0205, 0x020A
    KEYS = [0x57, 0x41, 0x53, 0x44, 0x20, 0x1B, 0x0D, 0x70]

    def __init__(self, pid: int):
        import threading
        self.pid = pid
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.posted = 0
        self.sent = 0
        self.foreground_seen = 0
        self.window_found_s: float | None = None

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> dict[str, Any]:
        self.stop_event.set()
        self.thread.join(timeout=5)
        return {"posted": self.posted, "sent": self.sent,
                "game_foreground_samples": self.foreground_seen, "window_found_s": self.window_found_s}

    def _game_window(self) -> int | None:
        user32 = ctypes.windll.user32
        enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
        best: list[tuple[int, int]] = []

        def on_top(hwnd: int, _: int) -> bool:
            owner = ctypes.c_ulong()
            user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(owner))
            if owner.value == self.pid and user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
                rect = (ctypes.c_long * 4)()
                user32.GetClientRect(ctypes.c_void_p(hwnd), rect)
                best.append(((rect[2] - rect[0]) * (rect[3] - rect[1]), hwnd))
            return True

        user32.EnumWindows(enum_proc(on_top), None)
        return max(best)[1] if best else None

    def _run(self) -> None:
        import random
        user32 = ctypes.windll.user32
        user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
        user32.SendMessageTimeoutW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t,
                                               ctypes.c_ssize_t, ctypes.c_uint, ctypes.c_uint,
                                               ctypes.c_void_p]
        user32.GetForegroundWindow.restype = ctypes.c_void_p
        rng = random.Random(5)
        t0 = time.monotonic()
        hwnd: int | None = None
        tick = 0
        while not self.stop_event.wait(0.015):
            if hwnd is None or not user32.IsWindow(ctypes.c_void_p(hwnd)):
                hwnd = self._game_window()
                if hwnd is None:
                    continue
                if self.window_found_s is None:
                    self.window_found_s = round(time.monotonic() - t0, 2)
            tick += 1
            x, y = rng.randrange(0, 1024), rng.randrange(0, 768)
            point = (y << 16) | x
            key = self.KEYS[tick % len(self.KEYS)]
            batch = [(self.WM_MOUSEMOVE, 0, point)]
            if tick % 4 == 0:
                batch += [(self.WM_KEYDOWN, key, 1), (self.WM_CHAR, ord("x"), 1), (self.WM_KEYUP, key, 0xC0000001)]
            if tick % 6 == 0:
                batch += [(self.WM_LBUTTONDOWN, 1, point), (self.WM_LBUTTONUP, 0, point)]
            if tick % 9 == 0:
                batch += [(self.WM_RBUTTONDOWN, 2, point), (self.WM_RBUTTONUP, 0, point),
                          (self.WM_MOUSEWHEEL, (120 << 16), point)]
            for message, wparam, lparam in batch:
                if user32.PostMessageW(ctypes.c_void_p(hwnd), message, wparam, lparam):
                    self.posted += 1
            if tick % 10 == 0:
                result = ctypes.c_size_t()
                for message, wparam, lparam in ((self.WM_MOUSEMOVE, 0, point), (self.WM_KEYDOWN, key, 1),
                                                (self.WM_KEYUP, key, 0xC0000001)):
                    if user32.SendMessageTimeoutW(ctypes.c_void_p(hwnd), message, wparam, lparam, 0x0002, 200,
                                                  ctypes.byref(result)):
                        self.sent += 1
            if user32.GetForegroundWindow() == hwnd:
                self.foreground_seen += 1


def post_close_to_process(pid: int) -> int:
    """Posts WM_CLOSE to the visible top-level windows of one process; returns their number."""
    user32 = ctypes.windll.user32
    enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    posted = 0

    def on_top(hwnd: int, _: int) -> bool:
        nonlocal posted
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
            user32.PostMessageW(ctypes.c_void_p(hwnd), 0x0010, None, None)
            posted += 1
        return True

    user32.EnumWindows(enum_proc(on_top), None)
    return posted


def security_alert_windows() -> list[str]:
    """Titles of visible top-level windows of a Windows Firewall prompt ("Windows Security
    Alert"), which a program receiving on a network address can raise."""
    user32 = ctypes.windll.user32
    enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    titles: list[str] = []

    def on_top(hwnd: int, _: int) -> bool:
        if user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
            buffer = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(ctypes.c_void_p(hwnd), buffer, 256)
            if "security alert" in buffer.value.lower() or "firewall" in buffer.value.lower():
                titles.append(buffer.value)
        return True

    user32.EnumWindows(enum_proc(on_top), None)
    return titles


def read_probe_events_partial(log_path: Path) -> list[dict[str, Any]]:
    """The complete lines of a log another process is still writing."""
    events: list[dict[str, Any]] = []
    if not log_path.is_file():
        return events
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        try:
            events.append(json.loads(line))
        except json.JSONDecodeError:
            pass
    return events


class MultiplayerServer:
    """FLServer.exe started by the runner with the probe (role server) on 127.0.0.1:<port>."""

    def __init__(self, staging_bin: Path, scenario_path: Path, log_path: Path, trace_path: Path,
                 port: int, max_seconds: float, overrides: list[tuple[str, str]]):
        self.staging_bin = staging_bin
        self.scenario_path = scenario_path
        self.log_path = log_path
        self.trace_path = trace_path
        self.console_path = log_path.with_name(log_path.name.replace(".server.log.jsonl", ".server_console.txt"))
        self.port = port
        self.max_seconds = max_seconds
        self.overrides = overrides
        self.proc: subprocess.Popen | None = None
        self.exit_code: int | None = None
        self.killed = False
        self.windows_at_kill: list[str] = []
        self.ready_seconds: float | None = None
        self.close_seconds: float | None = None

    def start(self) -> None:
        exe = self.staging_bin / "FLServer.exe"
        if not exe.is_file():
            raise FileNotFoundError(f"Staged FLServer.exe missing: {exe}")
        accts = mp_user_data_dir(MP_SERVER_USER_DIR) / "Accts" / "MultiPlayer"
        accts.mkdir(parents=True, exist_ok=True)
        cfg = server_config_bytes("fl_probe", "fl_probe test server", 4)
        (accts / "FLServer.cfg").write_bytes(cfg)
        texts = [cfg[4:4 + 0x42].decode("utf-16-le"), cfg[0x46:0x46 + 0x102].decode("utf-16-le")]
        problems = [p for t in texts for p in find_outside_hosts(t)]
        if problems:
            raise RuntimeError(f"FLServer.cfg names hosts other than loopback: {problems}")
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("FL_PROBE_")}
        env["FL_PROBE_ROLE"] = "server"
        env["FL_PROBE_SCENARIO"] = str(self.scenario_path)
        env["FL_PROBE_LOG"] = str(self.log_path)
        env["FL_PROBE_TRACE"] = str(self.trace_path)
        env["FL_PROBE_USER_DIR"] = str(MP_SERVER_USER_DIR)
        settings = [f"{k}={v}" for k, v in self.overrides if k != "max_seconds"]
        settings.append(f"max_seconds={self.max_seconds + MP_SERVER_EXTRA_SECONDS:.0f}")
        env["FL_PROBE_SET"] = ";".join(settings)
        # /c: the configuration above without the dialog; /p: the port; /l: the console log.
        self.proc = subprocess.Popen([str(exe), "/c", f"/p{self.port}", f"/l{self.console_path}"],
                                     cwd=str(self.staging_bin), env=env,
                                     startupinfo=no_activate_startupinfo(SW_SHOWMINNOACTIVE))

    def wait_ready(self) -> None:
        """Waits for the probe's dplay_host event (the DirectPlay session is hosted)."""
        assert self.proc is not None
        t0 = time.monotonic()
        while time.monotonic() - t0 < MP_SERVER_READY_TIMEOUT:
            code = self.proc.poll()
            events = read_probe_events_partial(self.log_path)
            guard = next((ev for ev in events if ev.get("event") == "net_guard"), None)
            if guard is not None and not guard.get("ok"):
                raise RuntimeError(f"The server's network guard is incomplete. Log: {self.log_path}")
            host = next((ev for ev in events if ev.get("event") == "dplay_host"), None)
            if host is not None:
                if not host.get("ok"):
                    raise RuntimeError(f"The server could not host the session ({host.get('hr')}). "
                                       f"Log: {self.log_path}")
                self.ready_seconds = round(time.monotonic() - t0, 1)
                return
            if code is not None:
                self.exit_code = code
                raise RuntimeError(f"FLServer.exe ended with code {code} before hosting."
                                   f"{message_box_report(self.log_path)} Log: {self.log_path}")
            time.sleep(0.1)
        raise RuntimeError(f"FLServer.exe did not host within {MP_SERVER_READY_TIMEOUT:.0f} s. "
                           f"Windows: {describe_process_windows(self.proc.pid)} Log: {self.log_path}")

    def stop(self) -> None:
        """WM_CLOSE to the server's window, then a wait; a server that does not end is killed
        (only this process, which the runner started)."""
        if self.proc is None or self.proc.poll() is not None:
            if self.proc is not None:
                self.exit_code = self.proc.returncode
            return
        post_close_to_process(self.proc.pid)
        t0 = time.monotonic()
        try:
            self.exit_code = self.proc.wait(timeout=MP_SERVER_CLOSE_TIMEOUT)
            self.close_seconds = round(time.monotonic() - t0, 2)
            return
        except subprocess.TimeoutExpired:
            pass
        self.windows_at_kill = describe_process_windows(self.proc.pid)
        self.killed = True
        self.proc.kill()
        self.exit_code = self.proc.wait(timeout=10)


def print_net_blocked(summary: dict[str, Any]) -> None:
    """The `net_blocked: <n>` lines of a run summary (client and, in multiplayer, server)."""
    sides = [("", summary)]
    if summary.get("server"):
        sides.append(("server ", summary["server"]))
    for label, side in sides:
        print(f"{label}net_blocked: {side['net_blocked']}")
        for key, count in sorted(side["net_blocked_destinations"].items()):
            mark = "not expected" if key in side["net_blocked_unexpected"] else "expected"
            print(f"  {count:4d} x {key} [{mark}]")


def foreground_frames(events: list[dict[str, Any]]) -> list[list[int | None]]:
    """The frame ranges `[first, last]` in which a game window was the real foreground window
    (`foreground` events; `last` is None when the run ended in front)."""
    ranges: list[list[int | None]] = []
    for ev in events:
        if ev.get("event") != "foreground":
            continue
        if ev.get("value"):
            ranges.append([ev.get("frame"), None])
        elif ranges and ranges[-1][1] is None:
            ranges[-1][1] = ev.get("frame")
    return ranges


def summarize_mp_server(server: MultiplayerServer, checks: list[tuple[str, str]],
                        allow: list[str]) -> dict[str, Any]:
    """The server side of a multiplayer run: exit, network guard (net_blocked.allow of [expect]
    and server.net_blocked.allow), the `server.` checks and the trace."""
    events = read_probe_events_partial(server.log_path)
    server_allow, checks = split_net_allow(checks)
    guard = net_guard_result(events, allow + server_allow)
    expect_results = check_expectations(events, checks)
    kinds = {ev.get("event") for ev in events}
    missing = [name for name in ("dll_attach", "net_guard", "dplay_host", "server_first_frame")
               if name not in kinds]
    trace: dict[str, Any] | None = None
    if server.trace_path.is_file():
        trace_events = read_probe_events_partial(server.trace_path)
        counts: dict[str, int] = {}
        for ev in trace_events:
            counts[ev.get("event", "?")] = counts.get(ev.get("event", "?"), 0) + 1
        trace = {"path": str(server.trace_path), "lines": len(trace_events), "events": counts}
    clean_exit = server.exit_code == 0 and not server.killed
    faults, heap_errors = fault_events(events)
    return {
        "log": str(server.log_path),
        "console_log": str(server.console_path),
        "trace": trace,
        "port": server.port,
        "ready_s": server.ready_seconds,
        "close_s": server.close_seconds,
        "foreground_frames": foreground_frames(events),
        "exit_code": server.exit_code,
        "killed": server.killed,
        "windows_at_kill": server.windows_at_kill,
        "missing_events": missing,
        "message_boxes": [ev for ev in events if ev.get("event") == "message_box"],
        "registry_writes": [ev for ev in events if ev.get("event") == "registry_write"],
        "expect": expect_results,
        "faults": faults,
        "heap_errors": heap_errors,
        "net_blocked": guard["blocked"],
        "net_blocked_destinations": guard["destinations"],
        "net_blocked_unexpected": guard["unexpected"],
        "passed": (clean_exit and not missing and guard["ok"] and not faults and not heap_errors
                   and all(r["ok"] for r in expect_results)),
    }


def fault_events(events: list[dict[str, Any]]) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    """The `fault` events (fault_log) and the failed heap checks (heap_check) of a probe log."""
    faults = [ev for ev in events if ev.get("event") == "fault"]
    heap_errors = [ev for ev in events if ev.get("event") in ("heap_check", "heap_check_quit")
                   and not ev.get("ok", True)]
    return faults, heap_errors


def prepare_mp_user_dirs() -> None:
    """Fresh per-user folders for server and client; the client gets a copy of the owner's
    PerfOptions.ini (read only), so it renders as in single-player runs."""
    for folder in (MP_SERVER_USER_DIR, MP_CLIENT_USER_DIR):
        if folder.exists():
            shutil.rmtree(folder)
        folder.mkdir(parents=True)
    owner_perf = get_user_freelancer_dir() / "PerfOptions.ini"
    if owner_perf.is_file():
        client_data = mp_user_data_dir(MP_CLIENT_USER_DIR)
        client_data.mkdir(parents=True, exist_ok=True)
        shutil.copy2(owner_perf, client_data / "PerfOptions.ini")


def remove_mp_user_dirs(keep_in: Path | None) -> None:
    """Copies both user folders (accounts, FLServer.cfg, the game's FLSpew.txt logs) to
    keep_in/server_user and keep_in/client_user (when given), then removes them."""
    for folder, name in ((MP_SERVER_USER_DIR, "server_user"), (MP_CLIENT_USER_DIR, "client_user")):
        if keep_in is not None:
            target = keep_in / name
            if target.exists():
                shutil.rmtree(target)
            if folder.is_dir():
                shutil.copytree(folder, target)
        if folder.exists():
            shutil.rmtree(folder, ignore_errors=True)


def run_scenario(
    scenario_path: Path,
    out_dir: Path | None = None,
    force_build: bool = False,
    timeout_override: float | None = None,
    bin_dir: Path | None = None,
    expect_set: str | None = None,
    run_label: str | None = None,
    probe_overrides: list[str] | None = None,
    disturb: bool = False,
) -> dict[str, Any]:
    scenario_path = scenario_path.resolve()
    other_processes = report_other_game_processes()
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
    # Multiplayer: `server.<event>.<field>` checks apply to the server's log.
    server_checks = [(k[len("server."):], v) for k, v in checks if k.startswith("server.")]
    checks = [(k, v) for k, v in checks if not k.startswith("server.")]
    multiplayer = probe_meta.get("multiplayer", "").strip().lower() == "true"
    mp_port = int(probe_meta.get("mp_port", str(MP_DEFAULT_PORT)))
    if multiplayer and probe_meta.get("save_file", "").strip():
        raise ValueError("A multiplayer scenario has no save_file; the server holds the character.")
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

    intro_movies = probe_meta.get("intro_movies", "").strip().lower() == "true"
    staging_bin = prepare_staging(probe_dll, char_name, repo_bin, intro_movies)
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

    # A multiplayer client and server use their own user folders and never touch the owner's.
    perf_backup: bytes | None = None
    autosave_backup: bytes | None = None
    if not multiplayer:
        perf_backup = perf_path.read_bytes() if perf_path.is_file() else None
        autosave_backup = autosave_path.read_bytes() if autosave_path.is_file() else None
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
    client_args = [str(freelancer_exe), "-w"]
    server: MultiplayerServer | None = None
    if multiplayer:
        account_name, account_sig = mp_account()
        env["FL_PROBE_ROLE"] = "client"
        env["FL_PROBE_USER_DIR"] = str(MP_CLIENT_USER_DIR)
        env["FL_PROBE_MP_ACCOUNT"] = f"{account_name},{account_sig}"
        # The client connects to this machine's own address: DirectPlay's connect to 127.0.0.1
        # gets no answer from the server. mp_host names another local address.
        mp_host = probe_meta.get("mp_host", "own").strip()
        if mp_host.lower() == "own":
            mp_host = own_ipv4_for_clients()
        elif not is_local_name(mp_host, {text.lower() for text, _ in own_addresses()}):
            raise ValueError(f"mp_host must be loopback or one of this machine's addresses: {mp_host}")
        client_args.append(f"-s{mp_host}:{mp_port}")
        server = MultiplayerServer(staging_bin, scenario_path, log_dir / f"{file_stem}.server.log.jsonl",
                                   log_dir / f"{file_stem}.server.trace.jsonl", mp_port, max_seconds,
                                   overrides)
        for stale in (server.log_path, server.trace_path):
            if stale.exists():
                stale.unlink()
        if not port_is_free(mp_port):
            raise RuntimeError(f"Port {mp_port} on {LOOPBACK_HOST} is in use; nothing was started.")

    t0 = time.monotonic()
    returncode: int | None = None
    timed_out = False
    dialog_held: str | None = None
    windows_at_timeout: list[str] = []
    firewall_prompts: list[str] = []
    staged_extra: list[Path] = []
    disturber: InputDisturber | None = None
    disturbance: dict[str, Any] | None = None
    client_seconds: float | None = None

    try:
        for src, dst in stage_files:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            staged_extra.append(dst)

        if save_src is not None:
            sp_dir.mkdir(parents=True, exist_ok=True)
            staged_save_path = sp_dir / staged_save_name
            shutil.copy2(save_src, staged_save_path)

        if server is not None:
            prepare_mp_user_dirs()
            server.start()
            server.wait_ready()

        client_t0 = time.monotonic()
        proc = subprocess.Popen(
            client_args,
            cwd=str(staging_bin),
            env=env,
            startupinfo=no_activate_startupinfo(SW_SHOWNOACTIVATE),
        )
        disturber = InputDisturber(proc.pid) if disturb else None
        if disturber is not None:
            disturber.start()
        # The wait polls the processes' dialog windows: one that stays open ends the run at once
        # instead of at the hard timeout.
        watch = DialogWatch()
        deadline = client_t0 + hard_timeout
        while True:
            try:
                returncode = proc.wait(timeout=DIALOG_POLL_SECONDS)
                client_seconds = time.monotonic() - client_t0
                break
            except subprocess.TimeoutExpired:
                pass
            pids = [proc.pid]
            if server is not None and server.proc is not None and server.proc.poll() is None:
                pids.append(server.proc.pid)
            dialog_held = watch.held(pids)
            if dialog_held is None and time.monotonic() < deadline:
                continue
            timed_out = dialog_held is None
            try:
                windows_at_timeout = describe_process_windows(proc.pid)
            except OSError:
                windows_at_timeout = []
            proc.kill()
            proc.wait(timeout=5)
            break
    finally:
        if disturber is not None:
            disturbance = disturber.stop()
        remove_staged_files(staged_extra)

        if staged_save_path is not None and staged_save_path.exists():
            staged_save_path.unlink()

        if server is not None:
            firewall_prompts = security_alert_windows()
            server.stop()
            remove_mp_user_dirs(log_dir)
        elif perf_backup is not None:
            perf_path.parent.mkdir(parents=True, exist_ok=True)
            perf_path.write_bytes(perf_backup)
        elif perf_path.exists():
            perf_path.unlink()

        if autosave_backup is not None:
            autosave_path.parent.mkdir(parents=True, exist_ok=True)
            autosave_path.write_bytes(autosave_backup)

    elapsed = time.monotonic() - t0

    if dialog_held is not None:
        raise RuntimeError(
            f"A dialog stayed open for {DIALOG_HOLD_SECONDS:.0f} s; the run was ended: {dialog_held}."
            f"{message_box_report(log_path)} Log: {log_path}"
        )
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
    if returncode == NET_GUARD_FAILED_EXIT_CODE:
        raise RuntimeError(f"The network guard could not be installed; the probe ended the game. "
                           f"Log: {log_path}")
    if returncode != 0:
        raise RuntimeError(
            f"freelancer.exe exited with non-zero code {returncode}."
            f"{message_box_report(log_path)} Log: {log_path}"
        )
    if not log_path.is_file():
        raise RuntimeError(f"Probe log was not written: {log_path}")

    events = read_probe_events(log_path)
    net_allow, checks = split_net_allow(checks)
    guard = net_guard_result(events, net_allow)
    if not guard["installed"]:
        raise RuntimeError(f"The network guard is not installed (no net_guard event with ok). Log: {log_path}")
    server_summary: dict[str, Any] | None = None
    if server is not None:
        server_summary = summarize_mp_server(server, server_checks, net_allow)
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
    # A scenario stopped at a failed step (on_failure = quit) skips the screenshots after it.
    stopped_early = "scenario_stopped" in event_types
    if (len(logged_shots) > len(expected_shots)
            or (len(logged_shots) < len(expected_shots) and not stopped_early)):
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

    wait_timeouts = [ev for ev in events
                     if ev.get("event") in ("wait_event_timeout", "wait_control_timeout", "wait_state_timeout")]
    expect_results = check_expectations(events, checks)
    controls_missing = [ev for ev in events if ev.get("event") == "control_not_found"]
    stopped = next((ev for ev in events if ev.get("event") == "scenario_stopped"), None)
    prompts_open = [ev for ev in events if ev.get("event") == "prompt_open"]
    faults, heap_errors = fault_events(events)
    passed = (not wait_timeouts and not controls_missing and stopped is None and not prompts_open
              and not faults and not heap_errors
              and all(r["ok"] for r in expect_results)
              and guard["ok"] and (server_summary is None or server_summary["passed"]))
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
        "client_s": round(client_seconds, 3) if client_seconds is not None else None,
        "quit_to_exit_ms": next((ev.get("quit_to_exit_ms") for ev in events if ev.get("event") == "dll_detach"), None),
        "quit_forced": next((ev for ev in events if ev.get("event") == "quit_forced"), None),
        "frame_rate": next((ev for ev in events if ev.get("event") == "frame_rate"), None),
        "input_isolation": next((ev for ev in events if ev.get("event") == "input_isolation"), None),
        "disturbance": disturbance,
        "animations": {name: sum(1 for ev in events if ev.get("event") == name)
                       for name in ("animation_started", "animation_skip", "animation_ended")},
        "other_game_processes": other_processes,
        "exit_code": returncode,
        "render_device": render_device.get("mode") if render_device else None,
        "skipped_screenshots": [
            {"step": ev.get("step"), "path": ev.get("path"), "reason": ev.get("detail")}
            for ev in skipped_pictures
        ],
        "message_boxes": [ev for ev in events if ev.get("event") == "message_box"],
        "foreground_frames": foreground_frames(events),
        "screenshots": [ev for ev in logged_shots if ev.get("step") not in skipped_steps],
        "videos": logged_video_stops,
        "frame_dissects": dissect_summaries,
        "events_count": len(events),
        "game_events": traced,
        "wait_event_timeouts": wait_timeouts,
        "controls_not_found": controls_missing,
        "scenario_stopped": stopped,
        "prompts_open": [{k: ev.get(k) for k in ("when", "step", "name", "text")} for ev in prompts_open],
        "faults": faults,
        "heap_errors": heap_errors,
        "expect_set": expect_set or "",
        "expect": expect_results,
        "net_blocked": guard["blocked"],
        "net_blocked_destinations": guard["destinations"],
        "net_blocked_unexpected": guard["unexpected"],
        "server": server_summary,
        "server_net_blocked_unexpected": server_summary["net_blocked_unexpected"] if server_summary else [],
        "firewall_prompts": firewall_prompts,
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


# The player's server trace events a multiplayer comparison takes, values only.
MP_PLAYER_EVENTS = ("player", "money", "cargo")
# Message ids whose number and content follow real time (server ticks, client frames on a
# real-time server) and differ from run to run; compared by presence only.
MP_VARYING_PACKETS: tuple[int, ...] = ()


def packet_kinds(paths: list[Path]) -> dict[str, list[tuple[Any, Any]]]:
    """The `packet` lines of traces per kind `<side> 0x<id>`: (size, hash) in order."""
    kinds: dict[str, list[tuple[Any, Any]]] = {}
    for path in paths:
        if not path.is_file():
            continue
        for ev in read_probe_events(path):
            if ev.get("event") == "packet":
                kind = f"{ev.get('side')} 0x{int(ev.get('id', 0)):04x}"
                kinds.setdefault(kind, []).append((ev.get("size"), ev.get("hash")))
    return kinds


def compare_mp_runs(run_a: dict[str, Any], run_b: dict[str, Any],
                    tolerance: dict[str, float] | None, ignore_events: set[str],
                    varying: set[int]) -> dict[str, Any]:
    """Two multiplayer runs: the game's trace without packets (as compare_traces does), the
    player's `player`, `money` and `cargo` events of the server trace in order (values only: the
    server runs on real time), and the packets of both sides per kind as the sequence of size
    and payload hash; kinds in `varying` only have to occur in both runs."""
    client = compare_traces(Path(run_a["trace"]["path"]), Path(run_b["trace"]["path"]),
                            tolerance, set(ignore_events) | {"packet"})
    server_paths = []
    for run in (run_a, run_b):
        server_trace = (run.get("server") or {}).get("trace") or {}
        server_paths.append(Path(server_trace["path"]) if server_trace.get("path") else None)

    def player_events(path: Path | None) -> list[dict[str, Any]]:
        if path is None or not path.is_file():
            return []
        return [{k: v for k, v in ev.items() if k not in ("f", "t")}
                for ev in read_probe_events(path) if ev.get("event") in MP_PLAYER_EVENTS]

    player_a, player_b = player_events(server_paths[0]), player_events(server_paths[1])
    player_detail = None
    for index, (ev_a, ev_b) in enumerate(zip(player_a, player_b)):
        if ev_a != ev_b:
            player_detail = f"event {index + 1}: {json.dumps(ev_a)} / {json.dumps(ev_b)}"
            break
    if player_detail is None and len(player_a) != len(player_b):
        player_detail = f"{len(player_a)} / {len(player_b)} events"

    def side_paths(run: dict[str, Any], server_path: Path | None) -> list[Path]:
        return [Path(run["trace"]["path"])] + ([server_path] if server_path else [])

    kinds_a = packet_kinds(side_paths(run_a, server_paths[0]))
    kinds_b = packet_kinds(side_paths(run_b, server_paths[1]))
    packet_diffs = []
    for kind in sorted(set(kinds_a) | set(kinds_b)):
        seq_a, seq_b = kinds_a.get(kind, []), kinds_b.get(kind, [])
        if int(kind.split()[1], 16) in varying:
            if bool(seq_a) != bool(seq_b):
                packet_diffs.append(f"{kind}: {len(seq_a)} / {len(seq_b)} messages")
            continue
        if seq_a == seq_b:
            continue
        if len(seq_a) != len(seq_b):
            packet_diffs.append(f"{kind}: {len(seq_a)} / {len(seq_b)} messages")
        else:
            first = next(i for i, (x, y) in enumerate(zip(seq_a, seq_b)) if x != y)
            packet_diffs.append(f"{kind}: message {first + 1} of {len(seq_a)} differs")
    return {
        "same": client["same"] and player_detail is None and not packet_diffs,
        "client": client,
        "player_events": len(player_a),
        "player_detail": player_detail,
        "packet_kinds": len(set(kinds_a) | set(kinds_b)),
        "packets": (sum(len(v) for v in kinds_a.values()), sum(len(v) for v in kinds_b.values())),
        "packet_diffs": packet_diffs,
        "varying": sorted(varying),
    }


def format_mp_comparison(cmp: dict[str, Any]) -> str:
    lines = [f"{'same' if cmp['same'] else 'differ'} (multiplayer)",
             "  game trace without packets: " + format_comparison(cmp["client"]).replace("\n", "\n  "),
             f"  server player events: " + ("same" if cmp["player_detail"] is None else
                                            f"differ, {cmp['player_detail']}")
             + f" ({cmp['player_events']} events)",
             f"  packets: {cmp['packets'][0]} / {cmp['packets'][1]} in {cmp['packet_kinds']} kinds, "
             + (f"{len(cmp['packet_diffs'])} kinds differ" if cmp["packet_diffs"] else "same")
             + (f" (by presence only: {', '.join(f'0x{i:04x}' for i in cmp['varying'])})"
                if cmp["varying"] else "")]
    lines += [f"    {d}" for d in cmp["packet_diffs"]]
    return "\n".join(lines)


def compare_runs(run_a: dict[str, Any], run_b: dict[str, Any], tolerance: dict[str, float] | None,
                 ignore_events: set[str], varying: set[int]) -> tuple[bool, str]:
    """`compare_traces` for single-player runs, `compare_mp_runs` for multiplayer ones: whether
    they are the same, and the text to print."""
    if run_a.get("server") and run_b.get("server"):
        cmp = compare_mp_runs(run_a, run_b, tolerance, ignore_events, varying)
        return cmp["same"], format_mp_comparison(cmp)
    cmp = compare_traces(Path(run_a["trace"]["path"]), Path(run_b["trace"]["path"]),
                         tolerance, ignore_events)
    return cmp["same"], format_comparison(cmp)


def parse_packet_ids(values: list[str] | None) -> set[int]:
    """`--packet-vary` values (hex or decimal ids, comma lists allowed); default MP_VARYING_PACKETS."""
    if not values:
        return set(MP_VARYING_PACKETS)
    ids = set()
    for value in values:
        for part in value.split(","):
            if part.strip():
                ids.add(int(part.strip(), 0))
    return ids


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


SCENARIO_DIR = PACKAGE_DIR / "scenarios"


def select_regression_scenarios(names: list[str]) -> list[Path]:
    """`scenarios/regress_*.ini`, sorted; with names only those whose stem matches a name (the
    stem, the stem without `regress_`, or a glob pattern on either)."""
    available = sorted(SCENARIO_DIR.glob("regress_*.ini"))
    if not names:
        return available

    def matches(path: Path, name: str) -> bool:
        stem = path.stem.lower()
        pattern = name.lower().removesuffix(".ini")
        return (fnmatch.fnmatchcase(stem, pattern) or
                fnmatch.fnmatchcase(stem[len("regress_"):], pattern))

    unknown = [n for n in names if not any(matches(p, n) for p in available)]
    if unknown:
        raise ValueError(
            f"No regression scenario matches {unknown}; known: {[p.stem for p in available]}")
    return [p for p in available if any(matches(p, n) for n in names)]


def describe_stop(event: dict[str, Any]) -> str:
    """One line for a `scenario_stopped` event: the step, its action, the reason, the control."""
    selector = ", ".join(f"{key} {event[key]}" for key in ("control", "control_parent", "wait_for")
                         if event.get(key))
    return (f"scenario stopped at step {event.get('step')} ({event.get('action')}): "
            f"{event.get('reason')}" + (f" ({selector})" if selector else ""))


def describe_failed_checks(summary: dict[str, Any]) -> str:
    """The reasons a run did not pass, from its summary."""
    reasons = [f"{c['key']} = {c['observed']!r} (expected {c['expected']})"
               for c in summary["expect"] if not c["ok"]]
    if summary.get("scenario_stopped"):
        reasons.append(describe_stop(summary["scenario_stopped"]))
    for prompt in summary.get("prompts_open") or []:
        reasons.append(f"prompt open at the end ({prompt.get('name')}): {prompt.get('text')!r}")
    for key in ("wait_event_timeouts", "controls_not_found", "faults", "heap_errors"):
        if summary.get(key):
            reasons.append(f"{key} {len(summary[key])}")
    for key in ("net_blocked_unexpected", "server_net_blocked_unexpected"):
        if summary.get(key):
            reasons.append(f"{key}: {'; '.join(summary[key])}")
    server = summary.get("server")
    if server and not server["passed"]:
        reasons += [f"server {c['key']} = {c['observed']!r} (expected {c['expected']})"
                    for c in server["expect"] if not c["ok"]]
        for key in ("faults", "heap_errors"):
            if server.get(key):
                reasons.append(f"server {key} {len(server[key])}")
        if server["exit_code"] != 0 or server["killed"]:
            reasons.append(f"server exit code {server['exit_code']}{' (killed)' if server['killed'] else ''}")
        if server["missing_events"]:
            reasons.append(f"server events missing: {', '.join(server['missing_events'])}")
    return ", ".join(reasons) or "not passed"


def run_suite(bins: list[Path | None], names: list[str], expect_set: str | None,
              tolerance: dict[str, float] | None, ignore_events: set[str],
              overrides: list[str], force_build: bool = False, exact: bool = False) -> int:
    """Runs every selected regression scenario on one folder or on two (A, then B); one line per
    scenario, then the verdict. A scenario passes when every run passes its checks (it runs to
    the end, its [expect] events occur, no fault, no failed heap check, no unexpected
    net_blocked). With `exact` and two folders the traces must also be the same (as `compare`)."""
    scenarios = select_regression_scenarios(names)
    two = len(bins) == 2
    exact = exact and two
    counts = {"same": 0, "differ": 0, "passed": 0, "failed": 0}
    started = time.monotonic()
    for scenario in scenarios:
        label = scenario.stem
        runs: list[dict[str, Any]] = []
        error = None
        for run_label, bin_dir in zip(("A", "B") if two else ("suite",), bins):
            try:
                runs.append(run_for_trace(scenario, bin_dir, run_label, expect_set, force_build,
                                          overrides))
            except (RuntimeError, OSError, ValueError) as exc:
                error = f"run {run_label}: {str(exc).splitlines()[0]}"
                break
            force_build = False
        times = ", ".join(f"{r['elapsed_s']:.1f} s" for r in runs)
        if runs:
            times += f", net_blocked {sum(r['net_blocked'] for r in runs)}"
            in_front = [lbl for lbl, r in zip(("A", "B") if two else ("1",), runs)
                        if r.get("foreground_frames")]
            if in_front:
                times += f", window in the foreground in run {', '.join(in_front)}"
        if error is not None:
            counts["failed"] += 1
            print(f"{label}: failed ({error})", flush=True)
            continue
        failed_checks = [
            f"run {lbl}: {describe_failed_checks(r)}"
            for lbl, r in zip(("A", "B") if two else ("1",), runs) if not r["passed"]
        ]
        if failed_checks:
            counts["failed"] += 1
            print(f"{label}: failed ({'; '.join(failed_checks)}; {times})", flush=True)
            continue
        if not exact:
            counts["passed"] += 1
            print(f"{label}: passed ({runs[0]['trace']['lines']} trace lines, {times})", flush=True)
            continue
        cmp = compare_traces(Path(runs[0]["trace"]["path"]), Path(runs[1]["trace"]["path"]),
                             tolerance, ignore_events)
        if cmp["same"]:
            counts["same"] += 1
            print(f"{label}: same ({cmp['mode']}, {cmp['lines_a']} trace lines, {times})",
                  flush=True)
        else:
            counts["differ"] += 1
            print(f"{label}: " + format_comparison(cmp).replace("\n", "\n  ") + f"\n  ({times})",
                  flush=True)
    total = time.monotonic() - started
    if exact:
        ok = counts["same"] == len(scenarios)
        print(f"suite: {'same' if ok else 'not same'}: {counts['same']} same, {counts['differ']} "
              f"differ, {counts['failed']} failed of {len(scenarios)} ({total:.0f} s)")
    else:
        ok = counts["passed"] == len(scenarios)
        print(f"suite: {'passed' if ok else 'failed'}: {counts['passed']} passed, "
              f"{counts['failed']} failed of {len(scenarios)} ({total:.0f} s)")
    return 0 if ok else 1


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
    p_run.add_argument("--disturb", action="store_true",
                       help="Aim posted and sent mouse and keyboard messages at the game window during the "
                            "run (input isolation test).")
    p_run.add_argument("--label", default=None, help="Run label in the log file names.")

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
    for p in (p_cmp, p_rep):
        p.add_argument("--packet-vary", action="append", default=[], metavar="ID",
                       help="Multiplayer: message id (e.g. 0x0101) compared by presence only "
                            "(repeatable; default: the ids that follow real time).")

    p_suite = sub.add_parser(
        "suite",
        help="Run every scenarios/regress_*.ini on one or two binary folders; a scenario passes "
             "when every run passes its checks.",
    )
    p_suite.add_argument("--bin", type=Path, action="append", default=[],
                         help="Binary folder; once or twice (A, then B). Default: <repo>/bin once.")
    p_suite.add_argument("--exact", action="store_true",
                         help="With two folders: the traces of A and B must also be the same.")
    p_suite.add_argument("--pace", choices=("none", "realtime"), default=None,
                         help="virtual_clock_pace for every run (the scenarios use none); realtime "
                              "for checks of critical changes.")
    p_suite.add_argument("--only", action="append", default=[], metavar="NAME",
                         help="Scenario to run (stem, stem without regress_, or a glob); repeatable.")
    p_suite.add_argument("--expect", default=None, help="[expect.<name>] set applied to every run.")
    p_suite.add_argument("--tolerance", default=None, help=tolerance_help)
    p_suite.add_argument("--ignore-event", action="append", default=[],
                         help="Trace event kind left out of the comparison (repeatable).")
    p_suite.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_suite.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                         help="[probe] setting that replaces the scenarios', e.g. virtual_clock_pace=none (repeatable).")

    p_guard = sub.add_parser(
        "net-guard-test",
        help="Prove the network guard without the game: net_guard_test.exe with fl_probe.dll.",
    )
    p_guard.add_argument("--force-build", action="store_true", help="Rebuild the probe and the test.")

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

    if args.command == "net-guard-test":
        return run_net_guard_test(args.force_build)

    if args.command == "suite":
        if len(args.bin) > 2:
            parser.error("suite takes --bin once or twice")
        bins: list[Path | None] = list(args.bin) or [None]
        try:
            select_regression_scenarios(args.only)
        except ValueError as exc:
            parser.error(str(exc))
        overrides = list(args.set) + ([f"virtual_clock_pace={args.pace}"] if args.pace else [])
        return run_suite(bins, args.only, args.expect, parse_tolerance(args.tolerance),
                         set(args.ignore_event), overrides, args.force_build, args.exact)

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
        same, text = compare_runs(runs[0], runs[1], tolerance, set(args.ignore_event),
                                  parse_packet_ids(args.packet_vary))
        print(text)
        return 0 if same and all(r["passed"] for r in runs) else 1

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
                same, text = compare_runs(runs[0], summary, tolerance, set(args.ignore_event),
                                          parse_packet_ids(args.packet_vary))
                all_same = all_same and same
                line += "\n  vs run 1: " + text.replace("\n", "\n  ")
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
            disturb=args.disturb,
            run_label=args.label,
        )
        print(json.dumps(summary, indent=2))
        if summary.get("quit_forced"):
            forced = summary["quit_forced"]
            print(f"the game did not exit after the quit; the probe ended it after {forced.get('after_ms')} ms "
                  f"({forced.get('reason')})")
        if summary.get("scenario_stopped"):
            print(describe_stop(summary["scenario_stopped"]))
        for prompt in summary.get("prompts_open") or []:
            print(f"prompt open at the end ({prompt.get('name')}): {prompt.get('text')!r}")
        print_net_blocked(summary)
        for first, last in summary.get("foreground_frames", []):
            print(f"game window in the foreground from frame {first} to "
                  f"{'the end' if last is None else f'frame {last}'}")
        for title in summary.get("firewall_prompts", []):
            print(f"firewall prompt open after the run: {title!r} (left as it is)")
        return 0 if summary["passed"] else 1

    return 1


if __name__ == "__main__":
    sys.exit(main())
