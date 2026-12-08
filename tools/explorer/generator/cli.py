"""CLI entry point for the Freelancer Code Explorer generator.

Usage (from repository root):
  python -m tools.explorer.generator extract [--jobs N] [--out DIR] [--cache DIR]
  python -m tools.explorer.generator validate-guides [--data DIR] [--cache DIR]
  python -m tools.explorer.generator serve [--port PORT] [--no-browser] [--extract-if-missing]
"""

from __future__ import annotations

import argparse
import functools
import http.server
import json
import os
import sys
import threading
import time
import urllib.parse
import webbrowser
from pathlib import Path

from .clang_extract import extract_all_tus
from .guides import build_and_validate_guides
from .model_builder import assemble_model, write_model_shards
from .projects import parse_solution_projects


def _find_roots() -> tuple[Path, Path]:
    explorer_root = Path(__file__).resolve().parent.parent
    repo_root = explorer_root.parent.parent
    return repo_root, explorer_root


def _load_existing_symbols_for_validation(data_dir: Path) -> dict[str, dict] | None:
    sym_dir = data_dir / "symbols"
    if not sym_dir.is_dir():
        return None
    symbols: dict[str, dict] = {}
    for p in sym_dir.glob("*.json"):
        try:
            chunk = json.loads(p.read_text(encoding="utf-8"))
            if isinstance(chunk, dict):
                symbols.update(chunk)
        except Exception:
            return None
    return symbols if symbols else None


def cmd_extract(args: argparse.Namespace) -> int:
    repo_root, explorer_root = _find_roots()
    out_dir = Path(args.out).resolve() if args.out else (explorer_root / "web" / "public" / "data")
    cache_dir = Path(args.cache).resolve() if args.cache else (explorer_root / ".cache" / "tu")
    only = set(args.only.split(",")) if args.only else None

    t0 = time.time()
    modules, files = parse_solution_projects(repo_root, explorer_root, config="Release")
    print(f"[projects] parsed {len(modules)} modules, {len(files)} source/header files", flush=True)

    tu_results, clang_stats = extract_all_tus(
        repo_root=repo_root,
        modules=modules,
        cache_dir=cache_dir,
        jobs=args.jobs,
        only_modules=only,
        skip_third_party=True,
        verbose=True,
    )

    model = assemble_model(
        repo_root=repo_root,
        explorer_root=explorer_root,
        modules=modules,
        files=files,
        tu_results=tu_results,
        clang_stats=clang_stats,
        verbose=True,
    )

    guides_bundle, guide_errors = build_and_validate_guides(repo_root, model["symbols"], files)
    if guide_errors:
        print("\n[guides] VALIDATION FAILED:", file=sys.stderr)
        for err in guide_errors:
            print("  " + err.format(), file=sys.stderr)
        return 2

    print(f"[guides] validated {len(guides_bundle['guides'])} guide file(s) with 0 errors", flush=True)

    write_stats = write_model_shards(
        repo_root=repo_root,
        out_data_dir=out_dir,
        files=files,
        model=model,
        guides_bundle=guides_bundle,
        verbose=True,
    )

    summary = {
        "totalSeconds": round(time.time() - t0, 2),
        "clang": clang_stats,
        "overview": model["overview"]["stats"],
        "guidesCount": len(guides_bundle["guides"]),
        "write": write_stats,
    }
    if args.report:
        Path(args.report).write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"[done] total elapsed {summary['totalSeconds']}s", flush=True)
    return 0


def cmd_validate_guides(args: argparse.Namespace) -> int:
    repo_root, explorer_root = _find_roots()
    data_dir = Path(args.data).resolve() if args.data else (explorer_root / "web" / "public" / "data")
    cache_dir = Path(args.cache).resolve() if args.cache else (explorer_root / ".cache" / "tu")

    modules, files = parse_solution_projects(repo_root, explorer_root, config="Release")
    symbols = None if args.reparse else _load_existing_symbols_for_validation(data_dir)

    if symbols is None:
        print("[validate-guides] no pre-extracted symbols found; extracting via libclang (cached)...", flush=True)
        tu_results, clang_stats = extract_all_tus(
            repo_root=repo_root,
            modules=modules,
            cache_dir=cache_dir,
            jobs=args.jobs,
            skip_third_party=True,
            verbose=True,
        )
        model = assemble_model(
            repo_root=repo_root,
            explorer_root=explorer_root,
            modules=modules,
            files=files,
            tu_results=tu_results,
            clang_stats=clang_stats,
            verbose=False,
        )
        symbols = model["symbols"]

    guides_dir = Path(args.guides_dir).resolve() if args.guides_dir else (repo_root / "docs" / "architecture")
    bundle, errors = build_and_validate_guides(repo_root, symbols, files, guides_dir=guides_dir)
    if errors:
        print(f"[validate-guides] FAILED with {len(errors)} error(s):", file=sys.stderr)
        for err in errors:
            print("  " + err.format(), file=sys.stderr)
        return 1

    print(
        f"[validate-guides] OK: {len(bundle['guides'])} guide file(s) validated against "
        f"{len(symbols)} extracted symbols and {len(files)} source files."
    )
    return 0


class _ExplorerRequestHandler(http.server.SimpleHTTPRequestHandler):
    """Serves prebuilt UI assets from ui_dir and extracted JSON shards from /data/ -> data_dir."""

    def __init__(self, *args, ui_dir: Path, data_dir: Path, **kwargs):
        self._ui_dir = ui_dir
        self._data_dir = data_dir
        super().__init__(*args, directory=str(ui_dir), **kwargs)

    def translate_path(self, path: str) -> str:
        parsed = urllib.parse.urlsplit(path)
        clean = urllib.parse.unquote(parsed.path)
        if clean == "/data" or clean.startswith("/data/"):
            rel = clean[len("/data"):].lstrip("/")
            parts = [p for p in rel.split("/") if p and p not in (".", "..")]
            return str(self._data_dir.joinpath(*parts))
        return super().translate_path(path)

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def log_message(self, format: str, *args):
        # Keep console output quiet unless an error status occurs
        if len(args) >= 2 and str(args[1]).startswith(("4", "5")):
            super().log_message(format, *args)


def cmd_serve(args: argparse.Namespace) -> int:
    _, explorer_root = _find_roots()
    ui_dir = Path(args.ui).resolve() if args.ui else (explorer_root / "ui")
    data_dir = Path(args.data).resolve() if args.data else (explorer_root / "web" / "public" / "data")

    if not (ui_dir / "index.html").is_file():
        print(
            f"[serve] UI shell not found at {ui_dir}. Run `npm --prefix tools/explorer/web run build` first.",
            file=sys.stderr,
        )
        return 1

    if not (data_dir / "overview.json").is_file():
        if args.extract_if_missing:
            print("[serve] Extracted data not found; running extraction first...", flush=True)
            ext_args = argparse.Namespace(
                jobs=args.jobs,
                out=str(data_dir),
                cache=None,
                only=None,
                report=None,
            )
            rc = cmd_extract(ext_args)
            if rc != 0:
                return rc
        else:
            print(
                f"[serve] Extracted data not found at {data_dir}.\n"
                f"Run `python -m tools.explorer.generator extract` first (or pass `--extract-if-missing`).",
                file=sys.stderr,
            )
            return 1

    handler = functools.partial(_ExplorerRequestHandler, ui_dir=ui_dir, data_dir=data_dir)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), handler)
    port = server.server_address[1]
    url = f"http://127.0.0.1:{port}/"
    print(f"[serve] Freelancer Code Explorer running at {url}", flush=True)
    print(f"[serve] UI:   {ui_dir}", flush=True)
    print(f"[serve] Data: {data_dir}", flush=True)
    print("[serve] Press Ctrl+C to stop.", flush=True)

    if not args.no_browser:
        threading.Timer(0.35, lambda: webbrowser.open(url)).start()

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n[serve] Stopped.")
    finally:
        server.server_close()
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="tools.explorer.generator", description="Freelancer Code Explorer generator")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_ext = sub.add_parser("extract", help="Extract model from solution + libclang and validate guides")
    p_ext.add_argument("--jobs", type=int, default=None, help="Parallel libclang worker count")
    p_ext.add_argument("--out", type=str, default=None, help="Output data directory (default: tools/explorer/web/public/data)")
    p_ext.add_argument("--cache", type=str, default=None, help="Per-TU cache directory (default: tools/explorer/.cache/tu)")
    p_ext.add_argument("--only", type=str, default=None, help="Comma-separated subset of modules (for quick dev runs)")
    p_ext.add_argument("--report", type=str, default=None, help="Write JSON timing/size report to path")
    p_ext.set_defaults(func=cmd_extract)

    p_val = sub.add_parser(
        "validate-guides",
        aliases=["validate-stories"],
        help="Validate all docs/architecture/*.md guide anchors without building the site",
    )
    p_val.add_argument("--data", type=str, default=None, help="Path to existing extracted data dir")
    p_val.add_argument("--cache", type=str, default=None, help="Per-TU cache directory if extraction is needed")
    p_val.add_argument("--guides-dir", "--stories-dir", dest="guides_dir", type=str, default=None, help="Override guides directory")
    p_val.add_argument("--jobs", type=int, default=None, help="Parallel libclang workers if reparse is needed")
    p_val.add_argument("--reparse", action="store_true", help="Ignore existing symbols dir and run cached libclang extraction")
    p_val.set_defaults(func=cmd_validate_guides)

    p_srv = sub.add_parser("serve", help="Serve the prebuilt UI shell and extracted data locally (no Node/npm required)")
    p_srv.add_argument("--port", type=int, default=0, help="Localhost port (0 = choose a free port automatically)")
    p_srv.add_argument("--ui", type=str, default=None, help="Prebuilt UI directory (default: tools/explorer/ui)")
    p_srv.add_argument("--data", type=str, default=None, help="Extracted data directory (default: tools/explorer/web/public/data)")
    p_srv.add_argument("--no-browser", action="store_true", help="Do not open a browser tab automatically")
    p_srv.add_argument("--extract-if-missing", action="store_true", help="Run extraction automatically if data/overview.json is missing")
    p_srv.add_argument("--jobs", type=int, default=None, help="Parallel libclang workers if extraction runs")
    p_srv.set_defaults(func=cmd_serve)

    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
