"""Guide parser, anchor resolver, media validator, and build-time validator for docs/architecture/*.md."""

from __future__ import annotations

import copy
import json
import re
from dataclasses import dataclass
from pathlib import Path

from . import SCHEMA_VERSION

IGNORED_DOCS = {"readme.md", "topics.md"}

IMAGE_EXTENSIONS = {".png", ".webp", ".jpg", ".jpeg", ".svg", ".gif"}
VIDEO_EXTENSIONS = {".webm", ".mp4"}
ALLOWED_MEDIA_EXTENSIONS = IMAGE_EXTENSIONS | VIDEO_EXTENSIONS

INLINE_REF_RE = re.compile(r"\[\[([^\[\]]+)\]\]")
MD_IMAGE_RE = re.compile(r'!\[([^\]]*)\]\(\s*(<[^>]+>|[^)\s]+)(\s+["\'][^"\']*["\'])?\s*\)')
INLINE_CODE_SPAN_RE = re.compile(r"(`+)(?:(?!\1).)*?\1")
EXCERPT_OPEN_RE = re.compile(r"^:::excerpt\s+(.+?)\s*$")
MEDIA_OPEN_RE = re.compile(r"^:::media(?:\s+(.*?))?\s*$")
FRAME_OPEN_RE = re.compile(r"^:::frame(?:\s+(.*?))?\s*$")
DIRECTIVE_CLOSE_RE = re.compile(r"^:::\s*$")
FENCE_RE = re.compile(r"^```([A-Za-z0-9_-]*)\s*$")
MERMAID_ANCHOR_RE = re.compile(r"^\s*%%\s*anchor\s+([A-Za-z0-9_-]+)\s*(?:->|=|:)\s*(.+?)\s*$")
MERMAID_CLICK_RE = re.compile(r'^\s*click\s+([A-Za-z0-9_-]+)\s+"symbol:([^"]+)"')
HOST_DRIVE_PATH_RE = re.compile(r"(?:^|[^A-Za-z0-9_:])[A-Za-z]:[/\\]")
HOST_POSIX_PATH_RE = re.compile(r"^/(?:[A-Za-z0-9._~-]+(?:/|$)|/)")
FUNCTION_SYMBOL_KINDS = {"function", "method", "ctor", "dtor", "conversion", "function_template"}
# Runtime symbolizers spell anonymous namespaces as "`anonymous namespace'::" (MSVC/DbgHelp) or
# "(anonymous namespace)::" (Clang/GCC); the extracted model omits the qualifier.
ANONYMOUS_NAMESPACE_RE = re.compile(r"`anonymous namespace'::|\(anonymous namespace\)::")


def strip_anonymous_namespace(name: str) -> str:
    """Remove anonymous-namespace qualifiers from a runtime function name."""
    return ANONYMOUS_NAMESPACE_RE.sub("", name)


@dataclass
class ValidationError:
    guide: str
    line: int
    directive: str
    message: str

    def format(self) -> str:
        return f"{self.guide}:{self.line}: [{self.directive}] {self.message}"


class AnchorResolver:
    """Resolves guide anchors (symbol names, qualified names, module-qualified names, or file paths)."""

    def __init__(self, symbols: dict[str, dict], files: dict[str, object]):
        self.symbols = symbols
        self.files = files
        self._file_by_lower = {p.lower(): p for p in files}
        self._by_qname: dict[str, list[str]] = {}
        self._by_mod_qname: dict[str, list[str]] = {}
        self._by_display: dict[str, list[str]] = {}
        self._module_by_lower: dict[str, str] = {}
        self._func_bodies_by_file: dict[str, list[tuple[int, int, str]]] = {}

        for sid, sym in symbols.items():
            q = sym["qualifiedName"]
            mod = sym.get("module", "")
            if mod:
                self._module_by_lower.setdefault(mod.lower(), mod)
            self._by_qname.setdefault(q, []).append(sid)
            self._by_mod_qname.setdefault(f"{mod}::{q}", []).append(sid)
            disp = sym.get("displayName")
            if disp:
                # e.g. CShip::SetTarget(unsigned int)
                parent_q = q.rsplit("::", 1)[0] if "::" in q else ""
                full_disp = f"{parent_q}::{disp}" if parent_q else disp
                self._by_display.setdefault(full_disp, []).append(sid)
            if sym.get("kind") in FUNCTION_SYMBOL_KINDS:
                defn = sym.get("definition")
                body = sym.get("body")
                if (
                    isinstance(defn, dict)
                    and isinstance(defn.get("file"), str)
                    and isinstance(body, (list, tuple))
                    and len(body) == 2
                ):
                    start, end = body[0], body[1]
                    if (
                        isinstance(start, int)
                        and isinstance(end, int)
                        and not isinstance(start, bool)
                        and not isinstance(end, bool)
                        and 1 <= start <= end
                    ):
                        norm_f = defn["file"].replace("\\", "/").lower()
                        self._func_bodies_by_file.setdefault(norm_f, []).append((start, end, sid))

    def resolve_symbol_by_location(self, file_path: str | None, line: int | None) -> str | None:
        """Fallback lookup matching repo-relative file + 1-based line against function definition bodies."""
        if (
            not file_path
            or not isinstance(file_path, str)
            or not isinstance(line, int)
            or isinstance(line, bool)
            or line < 1
        ):
            return None
        norm = file_path.strip().replace("\\", "/").lower()
        if norm.startswith("./"):
            norm = norm[2:]
        if not norm:
            return None
        entries = self._func_bodies_by_file.get(norm)
        if not entries and not norm.startswith("src/"):
            entries = self._func_bodies_by_file.get("src/" + norm)
        if not entries:
            return None
        hits = [(start, end, sid) for start, end, sid in entries if start <= line <= end]
        if not hits:
            return None
        hits.sort(key=lambda item: (item[1] - item[0], item[0], item[2]))
        return hits[0][2]

    def resolve_stack_frame(
        self,
        function_name: str | None,
        file_path: str | None = None,
        line: int | None = None,
        module_name: str | None = None,
    ) -> str | None:
        """Best-effort resolution for a runtime stack frame to a symbolId."""
        fn = strip_anonymous_namespace(function_name.strip()) if isinstance(function_name, str) else ""
        if fn:
            kind, target, err = self.resolve(fn)
            if err is None and kind == "symbol" and target:
                cands = self._by_qname.get(fn) or self._by_mod_qname.get(fn) or []
                if len(cands) > 1:
                    loc_sid = self.resolve_symbol_by_location(file_path, line)
                    if loc_sid and loc_sid in cands:
                        return loc_sid
                return target

            loc_sid = self.resolve_symbol_by_location(file_path, line)
            if loc_sid:
                return loc_sid

            if isinstance(module_name, str) and module_name.strip():
                mod_stem = Path(module_name.strip()).stem.lower()
                mod_canonical = self._module_by_lower.get(mod_stem)
                if mod_canonical:
                    mkind, mtarget, merr = self.resolve(f"{mod_canonical}::{fn}")
                    if merr is None and mkind == "symbol" and mtarget:
                        return mtarget
            return None

        return self.resolve_symbol_by_location(file_path, line)

    def resolve(self, raw_anchor: str) -> tuple[str | None, str | None, str | None]:
        """Return (kind, target_id, error_message). kind is 'symbol' or 'file'."""
        anchor = raw_anchor.strip()
        if not anchor:
            return None, None, "empty anchor"

        # 1. File path?
        norm_f = anchor.replace("\\", "/")
        if norm_f.lower() in self._file_by_lower:
            return "file", self._file_by_lower[norm_f.lower()], None
        if ("src/" + norm_f).lower() in self._file_by_lower:
            return "file", self._file_by_lower[("src/" + norm_f).lower()], None

        # 2. Exact symbolId
        if anchor in self.symbols:
            return "symbol", anchor, None

        # 3. Full signature display name (for overloaded methods)
        if anchor in self._by_display:
            cands = self._by_display[anchor]
            if len(cands) == 1:
                return "symbol", cands[0], None
            return None, None, f"ambiguous overload '{anchor}': matches {', '.join(cands[:5])}"

        # 4. Module-qualified name (Module::Class::Method)
        if anchor in self._by_mod_qname:
            cands = self._by_mod_qname[anchor]
            if len(cands) == 1:
                return "symbol", cands[0], None
            # Multiple overloads in the same module -> pick primary or require signature
            return "symbol", cands[0], None

        # 5. Qualified name (Class::Method)
        if anchor in self._by_qname:
            cands = self._by_qname[anchor]
            if len(cands) == 1:
                return "symbol", cands[0], None
            mods = sorted({self.symbols[c]["module"] for c in cands})
            if len(mods) > 1:
                return (
                    None,
                    None,
                    f"ambiguous symbol '{anchor}' across modules ({', '.join(mods)}); qualify as Module::{anchor}",
                )
            # Same-module overload: prefer one with definition, else first
            with_def = [c for c in cands if self.symbols[c].get("definition")]
            return "symbol", (with_def[0] if with_def else cands[0]), None

        return None, None, f"unresolved anchor '{anchor}'"


def _parse_front_matter(text: str, guide_rel: str) -> tuple[dict, str, int, list[ValidationError]]:
    """Parse simple YAML front matter (key: value and key:\\n  - item or key: [a, b])."""
    errors: list[ValidationError] = []
    lines = text.splitlines()
    if not lines or lines[0].strip() != "---":
        errors.append(ValidationError(guide_rel, 1, "front-matter", "missing opening '---' YAML front matter"))
        return {}, text, 1, errors

    end_idx = None
    for i in range(1, len(lines)):
        if lines[i].strip() == "---":
            end_idx = i
            break
    if end_idx is None:
        errors.append(ValidationError(guide_rel, 1, "front-matter", "unterminated YAML front matter"))
        return {}, text, 1, errors

    meta: dict = {}
    cur_list_key: str | None = None
    for idx in range(1, end_idx):
        raw = lines[idx]
        stripped = raw.strip()
        if not stripped or stripped.startswith("#"):
            continue
        if stripped.startswith("- ") and cur_list_key is not None:
            val = stripped[2:].strip().strip('"').strip("'")
            meta[cur_list_key].append(val)
            continue
        if ":" in stripped:
            k, v = stripped.split(":", 1)
            k = k.strip()
            v = v.strip()
            cur_list_key = None
            if v == "":
                meta[k] = []
                cur_list_key = k
            elif v.startswith("[") and v.endswith("]"):
                inner = v[1:-1].strip()
                if not inner:
                    meta[k] = []
                else:
                    meta[k] = [x.strip().strip('"').strip("'") for x in inner.split(",") if x.strip()]
            elif v.lower() in ("true", "false"):
                meta[k] = v.lower() == "true"
            else:
                meta[k] = v.strip('"').strip("'")
        else:
            errors.append(ValidationError(guide_rel, idx + 1, "front-matter", f"invalid line '{stripped}'"))

    for req in ("title", "summary", "audience", "symbols"):
        if req not in meta or not meta[req]:
            errors.append(ValidationError(guide_rel, 1, "front-matter", f"missing required field '{req}'"))

    body = "\n".join(lines[end_idx + 1 :])
    return meta, body, end_idx + 2, errors


def _extract_excerpt_lines(
    repo_root: Path,
    resolver: AnchorResolver,
    anchor: str,
    from_pat: str | None,
    to_pat: str | None,
) -> tuple[dict | None, str | None]:
    kind, target, err = resolver.resolve(anchor)
    if err or not target:
        return None, err or f"unresolved excerpt anchor '{anchor}'"

    if kind == "symbol":
        sym = resolver.symbols[target]
        loc = sym.get("definition") or sym.get("declaration")
        if not loc:
            return None, f"symbol '{target}' has no source location"
        file_path = loc["file"]
        body = sym.get("body")
        abs_p = repo_root / file_path
        if not abs_p.is_file():
            return None, f"file '{file_path}' not found on disk"
        all_lines = abs_p.read_text(encoding="utf-8", errors="replace").splitlines()
        if body:
            seg_start, seg_end = body[0], body[1]
        else:
            seg_start = loc["line"]
            seg_end = min(len(all_lines), loc["line"] + 20)
        symbol_id = target
        symbol_name = sym["qualifiedName"]
        module = sym["module"]
    else:
        file_path = target
        abs_p = repo_root / file_path
        if not abs_p.is_file():
            return None, f"file '{file_path}' not found on disk"
        all_lines = abs_p.read_text(encoding="utf-8", errors="replace").splitlines()
        seg_start, seg_end = 1, len(all_lines)
        symbol_id = None
        symbol_name = Path(file_path).name
        fr = resolver.files.get(file_path)
        module = getattr(fr, "module", "") if fr else ""

    seg_lines = all_lines[seg_start - 1 : seg_end]

    if from_pat:
        start_rel = None
        try:
            rx_from = re.compile(from_pat)
        except re.error as e:
            return None, f"invalid 'from' regex '{from_pat}': {e}"
        for idx, ln in enumerate(seg_lines):
            if rx_from.search(ln):
                start_rel = idx
                break
        if start_rel is None:
            return None, f"pattern from='{from_pat}' not found inside '{anchor}' ({file_path}:{seg_start}-{seg_end})"
    else:
        start_rel = 0

    if to_pat:
        end_rel = None
        try:
            rx_to = re.compile(to_pat)
        except re.error as e:
            return None, f"invalid 'to' regex '{to_pat}': {e}"
        for idx in range(start_rel, len(seg_lines)):
            if rx_to.search(seg_lines[idx]):
                end_rel = idx
                break
        if end_rel is None:
            return None, f"pattern to='{to_pat}' not found after start inside '{anchor}' ({file_path}:{seg_start}-{seg_end})"
    else:
        end_rel = len(seg_lines) - 1

    chosen = seg_lines[start_rel : end_rel + 1]
    actual_start = seg_start + start_rel
    actual_end = seg_start + end_rel

    return (
        {
            "anchor": anchor,
            "symbolId": symbol_id,
            "symbolName": symbol_name,
            "module": module,
            "file": file_path,
            "startLine": actual_start,
            "endLine": actual_end,
            "code": "\n".join(chosen),
        },
        None,
    )


def _is_external_or_absolute_path(cleaned: str) -> tuple[bool, bool]:
    """Return (is_external_url, is_absolute_or_drive_path)."""
    is_url = bool(re.match(r"^[A-Za-z][A-Za-z0-9+.-]*://", cleaned)) or cleaned.lower().startswith("data:")
    is_abs = cleaned.startswith(("/", "\\")) or Path(cleaned).is_absolute() or bool(re.match(r"^[A-Za-z]:", cleaned))
    return is_url, is_abs


def _validate_arch_rel_file(
    arch_root: Path,
    guide_dir: Path,
    raw_target: str,
    what: str = "media",
) -> tuple[Path | None, str | None, str | None]:
    """Resolve and validate a relative file target under docs/architecture/."""
    cleaned = raw_target.strip().strip('"').strip("'")
    if not cleaned:
        return None, None, f"empty {what} path"
    is_url, is_abs = _is_external_or_absolute_path(cleaned)
    if is_url:
        return None, None, f"external {what} URL '{cleaned}' is not allowed; store {what} under docs/architecture/"
    if is_abs:
        return None, None, f"{what} path '{cleaned}' must be relative to docs/architecture/"

    norm_input = cleaned.replace("\\", "/")
    arch_resolved = arch_root.resolve()
    candidate = (guide_dir / norm_input).resolve()
    try:
        norm_rel = candidate.relative_to(arch_resolved).as_posix()
    except ValueError:
        return None, None, f"{what} path '{cleaned}' escapes docs/architecture/"

    if not candidate.is_file():
        return candidate, norm_rel, f"{what} file '{norm_rel}' not found on disk"

    return candidate, norm_rel, None


def _validate_media_target(
    arch_root: Path,
    guide_dir: Path,
    raw_target: str,
) -> tuple[str | None, str | None, str | None]:
    """Resolve and validate a relative media target under docs/architecture/."""
    candidate, norm_rel, err = _validate_arch_rel_file(arch_root, guide_dir, raw_target, what="media")
    if err is not None:
        if candidate is not None and norm_rel is not None and not candidate.is_file():
            # Preserve historical extension validation before existence check for invalid formats.
            ext = candidate.suffix.lower()
            if ext not in ALLOWED_MEDIA_EXTENSIONS:
                return None, None, f"unsupported media extension '{ext or '(none)'}' for '{norm_rel}'"
        return None, None, err

    assert candidate is not None and norm_rel is not None
    ext = candidate.suffix.lower()
    if ext in IMAGE_EXTENSIONS:
        media_kind = "image"
    elif ext in VIDEO_EXTENSIONS:
        media_kind = "video"
    else:
        return None, None, f"unsupported media extension '{ext or '(none)'}' for '{norm_rel}'"

    return norm_rel, media_kind, None


def _validate_repo_relative_file(repo_root: Path, raw_path: str, kind_label: str = "recipe") -> tuple[str | None, str | None]:
    """Validate an optional repository-relative file path."""
    cleaned = raw_path.strip().strip('"').strip("'")
    if not cleaned:
        return None, None
    is_url, is_abs = _is_external_or_absolute_path(cleaned)
    if is_url or is_abs:
        return None, f"{kind_label} path '{cleaned}' must be repository-relative"

    repo_resolved = repo_root.resolve()
    candidate = (repo_root / cleaned.replace("\\", "/")).resolve()
    try:
        norm_rel = candidate.relative_to(repo_resolved).as_posix()
    except ValueError:
        return None, f"{kind_label} path '{cleaned}' escapes repository root"

    if not candidate.is_file():
        return None, f"{kind_label} file '{norm_rel}' not found on disk"
    return norm_rel, None


def _looks_like_host_path(value: str) -> bool:
    return bool(HOST_DRIVE_PATH_RE.search(value) or value.startswith("\\\\") or HOST_POSIX_PATH_RE.match(value))


def _find_host_path_violations(obj: object, json_path: str = "$") -> list[str]:
    """Recursively reject any string in frame.json that looks like an absolute or drive-letter host path."""
    violations: list[str] = []
    if isinstance(obj, dict):
        for k, v in obj.items():
            if isinstance(k, str) and _looks_like_host_path(k):
                violations.append(f"absolute/host path key is not allowed at {json_path}: {k!r}")
            violations.extend(_find_host_path_violations(v, f"{json_path}.{k}"))
    elif isinstance(obj, list):
        for idx, item in enumerate(obj):
            violations.extend(_find_host_path_violations(item, f"{json_path}[{idx}]"))
    elif isinstance(obj, str) and _looks_like_host_path(obj):
        violations.append(f"absolute/host path is not allowed at {json_path}: {obj!r}")
    return violations


def _validate_bundle_asset(
    bundle_dir: Path,
    arch_root: Path,
    raw_asset: object,
    field_name: str,
) -> tuple[str | None, str | None]:
    """Validate that an asset reference in frame.json is relative, stays inside bundle_dir, and exists."""
    if not isinstance(raw_asset, str) or not raw_asset.strip():
        return None, f"missing or empty asset path for '{field_name}'"
    cleaned = raw_asset.strip()
    is_url, is_abs = _is_external_or_absolute_path(cleaned)
    if is_url:
        return None, f"external URL '{cleaned}' for '{field_name}' is not allowed"
    if is_abs:
        return None, f"asset path '{cleaned}' for '{field_name}' must be relative to the bundle directory"

    bundle_resolved = bundle_dir.resolve()
    arch_resolved = arch_root.resolve()
    candidate = (bundle_dir / cleaned.replace("\\", "/")).resolve()
    try:
        candidate.relative_to(bundle_resolved)
    except ValueError:
        return None, f"asset path '{cleaned}' for '{field_name}' escapes bundle directory"

    try:
        arch_rel = candidate.relative_to(arch_resolved).as_posix()
    except ValueError:
        return None, f"asset path '{cleaned}' for '{field_name}' escapes docs/architecture/"

    if not candidate.is_file():
        return None, f"bundle asset '{cleaned}' for '{field_name}' not found on disk"

    return arch_rel, None


def _parse_and_enrich_frame_bundle(
    frame_abs: Path,
    frame_rel: str,
    arch_root: Path,
    resolver: AnchorResolver,
    initial_stage: str | None,
    caption: str,
    recipe_norm: str | None,
    linked_symbols: set[str],
    referenced_media: set[str],
) -> tuple[dict | None, dict | None, list[str]]:
    """Validate frame.json, enrich stack frames with symbolIds, and return (block, bundle_entry, errors)."""
    errs: list[str] = []
    try:
        raw_text = frame_abs.read_text(encoding="utf-8")
        raw_data = json.loads(raw_text)
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        return None, None, [f"failed to parse '{frame_rel}': {exc}"]

    if not isinstance(raw_data, dict):
        return None, None, [f"'{frame_rel}' must contain a JSON object"]

    data = copy.deepcopy(raw_data)

    host_violations = _find_host_path_violations(data)
    errs.extend(host_violations)

    if data.get("kind") != "fl-frame-capture":
        errs.append(f"invalid kind in '{frame_rel}': expected 'fl-frame-capture', got {data.get('kind')!r}")

    sv = data.get("schemaVersion")
    if type(sv) is not int or sv != 1:
        errs.append(f"unsupported schemaVersion in '{frame_rel}': expected 1, got {sv!r}")

    capture = data.get("capture")
    stages = data.get("stages")
    draws = data.get("draws")
    if not isinstance(capture, dict):
        errs.append(f"missing or invalid 'capture' object in '{frame_rel}'")
    if not isinstance(stages, list):
        errs.append(f"missing or invalid 'stages' array in '{frame_rel}'")
    if not isinstance(draws, list):
        errs.append(f"missing or invalid 'draws' array in '{frame_rel}'")

    if not isinstance(capture, dict) or not isinstance(stages, list) or not isinstance(draws, list):
        return None, None, errs

    draw_count = capture.get("drawCount")
    stage_count = capture.get("stageCount")
    width = capture.get("width")
    height = capture.get("height")

    if type(draw_count) is not int or draw_count != len(draws):
        errs.append(f"capture.drawCount ({draw_count!r}) does not match len(draws) ({len(draws)})")
    if type(stage_count) is not int or stage_count != len(stages):
        errs.append(f"capture.stageCount ({stage_count!r}) does not match len(stages) ({len(stages)})")
    if type(width) is not int or width <= 0:
        errs.append(f"capture.width must be a positive integer, got {width!r}")
    if type(height) is not int or height <= 0:
        errs.append(f"capture.height must be a positive integer, got {height!r}")

    bundle_dir = frame_abs.parent
    bundle_assets: set[str] = set()

    final_rel, final_err = _validate_bundle_asset(bundle_dir, arch_root, capture.get("final"), "capture.final")
    if final_err:
        errs.append(final_err)
    elif final_rel:
        bundle_assets.add(final_rel)

    if capture.get("assemblyVideo") is not None:
        vid_rel, vid_err = _validate_bundle_asset(
            bundle_dir, arch_root, capture.get("assemblyVideo"), "capture.assemblyVideo"
        )
        if vid_err:
            errs.append(vid_err)
        elif vid_rel:
            bundle_assets.add(vid_rel)

    stage_ids: set[str] = set()
    for idx, stage in enumerate(stages):
        if not isinstance(stage, dict):
            errs.append(f"stages[{idx}] must be an object")
            continue
        sid = stage.get("id")
        if not isinstance(sid, str) or not sid.strip():
            errs.append(f"stages[{idx}].id must be a non-empty string")
        else:
            stage_ids.add(sid)
        img_rel, img_err = _validate_bundle_asset(bundle_dir, arch_root, stage.get("image"), f"stages[{idx}].image")
        if img_err:
            errs.append(img_err)
        elif img_rel:
            bundle_assets.add(img_rel)

    if initial_stage and initial_stage not in stage_ids:
        avail = ", ".join(sorted(stage_ids)) or "(none)"
        errs.append(f"unknown initial stage '{initial_stage}' in '{frame_rel}' (available: {avail})")

    for idx, draw in enumerate(draws):
        if not isinstance(draw, dict):
            errs.append(f"draws[{idx}] must be an object")
            continue
        thumb_rel, thumb_err = _validate_bundle_asset(bundle_dir, arch_root, draw.get("thumb"), f"draws[{idx}].thumb")
        if thumb_err:
            errs.append(thumb_err)
        elif thumb_rel:
            bundle_assets.add(thumb_rel)

        mask_rel, mask_err = _validate_bundle_asset(bundle_dir, arch_root, draw.get("mask"), f"draws[{idx}].mask")
        if mask_err:
            errs.append(mask_err)
        elif mask_rel:
            bundle_assets.add(mask_rel)

    if errs:
        return None, None, errs

    # Best-effort symbol enrichment
    for stage in stages:
        dom = stage.get("dominantCallers")
        if isinstance(dom, list):
            for caller in dom:
                if isinstance(caller, str) and caller.strip():
                    ckind, ctarget, cerr = resolver.resolve(strip_anonymous_namespace(caller.strip()))
                    if cerr is None and ckind == "symbol" and ctarget:
                        linked_symbols.add(ctarget)

    for draw in draws:
        stack = draw.get("stack")
        if isinstance(stack, list):
            for frame in stack:
                if isinstance(frame, dict):
                    resolved_sid = resolver.resolve_stack_frame(
                        frame.get("function"),
                        frame.get("file"),
                        frame.get("line"),
                        frame.get("module"),
                    )
                    frame["symbolId"] = resolved_sid
                    if resolved_sid is not None:
                        linked_symbols.add(resolved_sid)

    referenced_media.update(bundle_assets)

    frame_block: dict = {
        "type": "frame",
        "src": frame_rel,
        "summary": {
            "drawCount": draw_count,
            "stageCount": stage_count,
            "width": width,
            "height": height,
        },
    }
    if caption:
        frame_block["caption"] = caption
    if recipe_norm:
        frame_block["recipe"] = recipe_norm
    if initial_stage:
        frame_block["initialStage"] = initial_stage

    return frame_block, {"data": data, "assets": sorted(bundle_assets)}, []


def _parse_symbol_list(raw: str) -> list[str]:
    """Parse '[A, B]' or 'A, B' symbol lists while preserving commas inside parameter lists/templates."""
    text = raw.strip()
    if text.startswith("[") and text.endswith("]"):
        text = text[1:-1].strip()
    if not text:
        return []
    items: list[str] = []
    cur: list[str] = []
    paren_depth = 0
    angle_depth = 0
    for ch in text:
        if ch == "(":
            paren_depth += 1
        elif ch == ")" and paren_depth > 0:
            paren_depth -= 1
        elif ch == "<":
            angle_depth += 1
        elif ch == ">" and angle_depth > 0:
            angle_depth -= 1
        elif ch == "," and paren_depth == 0 and angle_depth == 0:
            tok = "".join(cur).strip().strip('"').strip("'")
            if tok:
                items.append(tok)
            cur.clear()
            continue
        cur.append(ch)
    tok = "".join(cur).strip().strip('"').strip("'")
    if tok:
        items.append(tok)
    return items


def _process_prose_images(
    raw: str,
    arch_root: Path,
    guide_dir: Path,
    guide_rel: str,
    line_no: int,
    errors: list[ValidationError],
    referenced_media: set[str],
) -> str:
    """Validate and rewrite relative Markdown image links ![alt](media/...) outside inline code spans."""
    def repl_img(m: re.Match) -> str:
        alt = m.group(1)
        raw_target = m.group(2)
        title_part = m.group(3) or ""
        target = raw_target[1:-1] if raw_target.startswith("<") and raw_target.endswith(">") else raw_target
        norm_rel, _media_kind, err = _validate_media_target(arch_root, guide_dir, target)
        if err or not norm_rel:
            errors.append(ValidationError(guide_rel, line_no, f"image:{target}", err or "invalid image path"))
            return m.group(0)
        referenced_media.add(norm_rel)
        return f"![{alt}](./data/guides/{norm_rel}{title_part})"

    parts: list[str] = []
    pos = 0
    for code_m in INLINE_CODE_SPAN_RE.finditer(raw):
        if code_m.start() > pos:
            parts.append(MD_IMAGE_RE.sub(repl_img, raw[pos : code_m.start()]))
        parts.append(code_m.group(0))
        pos = code_m.end()
    if pos < len(raw):
        parts.append(MD_IMAGE_RE.sub(repl_img, raw[pos:]))
    return "".join(parts)


def parse_and_validate_guide(
    repo_root: Path,
    guide_path: Path,
    resolver: AnchorResolver,
    arch_root: Path | None = None,
    frame_bundles: dict[str, dict] | None = None,
) -> tuple[dict | None, list[ValidationError]]:
    """Parse a single guide Markdown file, resolving and validating all anchors and media."""
    guide_rel = guide_path.relative_to(repo_root).as_posix()
    text = guide_path.read_text(encoding="utf-8", errors="replace")
    meta, body, body_start_line, errors = _parse_front_matter(text, guide_rel)
    resolved_arch_root = arch_root or guide_path.parent

    linked_symbols: set[str] = set()
    referenced_media: set[str] = set()
    front_symbols: list[dict] = []
    for raw_sym in meta.get("symbols", []):
        kind, target, err = resolver.resolve(raw_sym)
        if err or kind != "symbol" or not target:
            errors.append(ValidationError(guide_rel, 1, "front-matter:symbols", err or f"'{raw_sym}' is not a symbol"))
        else:
            linked_symbols.add(target)
            sym = resolver.symbols[target]
            front_symbols.append({"symbolId": target, "name": sym["qualifiedName"], "module": sym["module"], "kind": sym["kind"]})

    blocks: list[dict] = []
    md_buf: list[str] = []

    def flush_md():
        if md_buf:
            content = "\n".join(md_buf).strip("\n")
            if content.strip():
                blocks.append({"type": "markdown", "content": content})
            md_buf.clear()

    body_lines = body.splitlines()
    i = 0
    in_code_fence = False
    while i < len(body_lines):
        line_no = body_start_line + i
        raw = body_lines[i]

        # Handle fenced code blocks (including ```mermaid)
        fm = FENCE_RE.match(raw)
        if fm and not in_code_fence:
            lang = fm.group(1).lower()
            if lang == "mermaid":
                flush_md()
                start_ln = line_no
                i += 1
                diag_lines: list[str] = []
                anchors: dict[str, dict] = {}
                while i < len(body_lines) and body_lines[i].strip() != "```":
                    cur_ln = body_start_line + i
                    ml = body_lines[i]
                    am = MERMAID_ANCHOR_RE.match(ml) or MERMAID_CLICK_RE.match(ml)
                    if am:
                        node_id, target_raw = am.group(1), am.group(2).strip()
                        kind, target, err = resolver.resolve(target_raw)
                        if err or not target:
                            errors.append(
                                ValidationError(
                                    guide_rel,
                                    cur_ln,
                                    f"mermaid:anchor:{node_id}",
                                    err or f"unresolved anchor '{target_raw}'",
                                )
                            )
                        else:
                            if kind == "symbol":
                                linked_symbols.add(target)
                                sym = resolver.symbols[target]
                                anchors[node_id] = {
                                    "kind": "symbol",
                                    "target": target,
                                    "name": sym["qualifiedName"],
                                    "module": sym["module"],
                                }
                            else:
                                anchors[node_id] = {
                                    "kind": "file",
                                    "target": target,
                                    "name": Path(target).name,
                                    "module": "",
                                }
                        # Strip %% anchor directives from rendered diagram source
                        if MERMAID_ANCHOR_RE.match(ml):
                            i += 1
                            continue
                    diag_lines.append(ml)
                    i += 1
                if i >= len(body_lines):
                    errors.append(ValidationError(guide_rel, start_ln, "mermaid", "unterminated ```mermaid block"))
                else:
                    i += 1  # consume closing ```
                blocks.append(
                    {
                        "type": "mermaid",
                        "code": "\n".join(diag_lines),
                        "anchors": anchors,
                    }
                )
                continue
            else:
                in_code_fence = True
                md_buf.append(raw)
                i += 1
                continue
        elif in_code_fence:
            md_buf.append(raw)
            if raw.strip() == "```":
                in_code_fence = False
            i += 1
            continue

        # Handle :::excerpt directive
        em = EXCERPT_OPEN_RE.match(raw)
        if em:
            flush_md()
            anchor = em.group(1).strip()
            start_ln = line_no
            i += 1
            opts: dict[str, str] = {}
            while i < len(body_lines) and not DIRECTIVE_CLOSE_RE.match(body_lines[i]):
                opt_line = body_lines[i].strip()
                if opt_line and ":" in opt_line:
                    ok, ov = opt_line.split(":", 1)
                    opts[ok.strip().lower()] = ov.strip()
                i += 1
            if i >= len(body_lines):
                errors.append(ValidationError(guide_rel, start_ln, f"excerpt:{anchor}", "unterminated :::excerpt block"))
            else:
                i += 1  # consume :::
            exc, err = _extract_excerpt_lines(repo_root, resolver, anchor, opts.get("from"), opts.get("to"))
            if err or exc is None:
                errors.append(ValidationError(guide_rel, start_ln, f"excerpt:{anchor}", err or "failed to resolve excerpt"))
            else:
                if opts.get("caption"):
                    exc["caption"] = opts["caption"]
                if exc["symbolId"]:
                    linked_symbols.add(exc["symbolId"])
                blocks.append({"type": "excerpt", **exc})
            continue

        # Handle :::media directive
        mm = MEDIA_OPEN_RE.match(raw)
        if mm:
            flush_md()
            rel_path = (mm.group(1) or "").strip()
            start_ln = line_no
            i += 1
            media_opts: dict[str, str] = {}
            sym_entries: list[str] = []
            cur_list_key: str | None = None
            while i < len(body_lines) and not DIRECTIVE_CLOSE_RE.match(body_lines[i]):
                opt_line = body_lines[i].strip()
                if opt_line.startswith("- ") and cur_list_key == "symbols":
                    item = opt_line[2:].strip().strip('"').strip("'")
                    if item:
                        sym_entries.append(item)
                elif opt_line and ":" in opt_line:
                    ok, ov = opt_line.split(":", 1)
                    key_l = ok.strip().lower()
                    val_s = ov.strip()
                    if key_l == "symbols":
                        cur_list_key = "symbols" if val_s == "" else None
                        if val_s:
                            sym_entries.extend(_parse_symbol_list(val_s))
                    else:
                        cur_list_key = None
                        media_opts[key_l] = val_s
                i += 1
            if i >= len(body_lines):
                errors.append(ValidationError(guide_rel, start_ln, f"media:{rel_path}", "unterminated :::media block"))
            else:
                i += 1  # consume :::

            norm_rel, media_kind, media_err = _validate_media_target(resolved_arch_root, guide_path.parent, rel_path)
            if media_err or not norm_rel or not media_kind:
                errors.append(
                    ValidationError(
                        guide_rel,
                        start_ln,
                        f"media:{rel_path}",
                        media_err or "invalid media path",
                    )
                )
            else:
                referenced_media.add(norm_rel)

            recipe_raw = media_opts.get("recipe", "")
            recipe_norm, recipe_err = _validate_repo_relative_file(repo_root, recipe_raw, kind_label="recipe")
            if recipe_err:
                errors.append(
                    ValidationError(
                        guide_rel,
                        start_ln,
                        f"media:{rel_path}",
                        recipe_err,
                    )
                )

            resolved_symbols: list[dict] = []
            for raw_sym in sym_entries:
                skind, starget, serr = resolver.resolve(raw_sym)
                if serr or skind != "symbol" or not starget:
                    errors.append(
                        ValidationError(
                            guide_rel,
                            start_ln,
                            f"media:{rel_path}",
                            serr or f"'{raw_sym}' is not a symbol",
                        )
                    )
                else:
                    linked_symbols.add(starget)
                    sym = resolver.symbols[starget]
                    resolved_symbols.append(
                        {
                            "symbolId": starget,
                            "name": sym["qualifiedName"],
                            "module": sym["module"],
                        }
                    )

            if norm_rel and media_kind:
                caption = media_opts.get("caption", "").strip()
                alt = media_opts.get("alt", "").strip() or caption or Path(norm_rel).name
                media_block: dict = {
                    "type": "media",
                    "mediaKind": media_kind,
                    "src": norm_rel,
                    "alt": alt,
                    "symbols": resolved_symbols,
                }
                if caption:
                    media_block["caption"] = caption
                if recipe_norm:
                    media_block["recipe"] = recipe_norm
                blocks.append(media_block)
            continue

        # Handle :::frame directive
        fm_frame = FRAME_OPEN_RE.match(raw)
        if fm_frame:
            flush_md()
            rel_path = (fm_frame.group(1) or "").strip()
            start_ln = line_no
            i += 1
            frame_opts: dict[str, str] = {}
            while i < len(body_lines) and not DIRECTIVE_CLOSE_RE.match(body_lines[i]):
                opt_line = body_lines[i].strip()
                if opt_line and not opt_line.startswith("#"):
                    if ":" in opt_line:
                        ok, ov = opt_line.split(":", 1)
                        frame_opts[ok.strip().lower()] = ov.strip()
                    else:
                        errors.append(
                            ValidationError(
                                guide_rel,
                                body_start_line + i,
                                f"frame:{rel_path}",
                                f"invalid option line '{opt_line}'",
                            )
                        )
                i += 1
            if i >= len(body_lines):
                errors.append(ValidationError(guide_rel, start_ln, f"frame:{rel_path}", "unterminated :::frame block"))
            else:
                i += 1  # consume :::

            frame_abs, frame_rel, frame_path_err = _validate_arch_rel_file(
                resolved_arch_root, guide_path.parent, rel_path, what="frame"
            )
            if frame_path_err or frame_abs is None or frame_rel is None:
                errors.append(
                    ValidationError(
                        guide_rel,
                        start_ln,
                        f"frame:{rel_path}",
                        frame_path_err or "invalid frame path",
                    )
                )

            recipe_raw = re.sub(r"\s+#.*$", "", frame_opts.get("recipe", "")).strip()
            recipe_norm, recipe_err = _validate_repo_relative_file(
                repo_root, recipe_raw, kind_label="recipe"
            )
            if recipe_err:
                errors.append(
                    ValidationError(
                        guide_rel,
                        start_ln,
                        f"frame:{rel_path}",
                        recipe_err,
                    )
                )

            initial_stage = re.sub(r"\s+#.*$", "", frame_opts.get("stage", "")).strip().strip('"').strip("'") or None
            caption = frame_opts.get("caption", "").strip()

            if frame_path_err is None and frame_abs is not None and frame_rel is not None:
                frame_block, bundle_entry, bundle_errs = _parse_and_enrich_frame_bundle(
                    frame_abs=frame_abs,
                    frame_rel=frame_rel,
                    arch_root=resolved_arch_root,
                    resolver=resolver,
                    initial_stage=initial_stage,
                    caption=caption,
                    recipe_norm=recipe_norm,
                    linked_symbols=linked_symbols,
                    referenced_media=referenced_media,
                )
                for berr in bundle_errs:
                    errors.append(ValidationError(guide_rel, start_ln, f"frame:{rel_path}", berr))
                if frame_block is not None:
                    blocks.append(frame_block)
                    if frame_bundles is not None and bundle_entry is not None:
                        frame_bundles[frame_rel] = bundle_entry
            continue

        # Validate & resolve inline [[...]] references inside prose lines
        def repl_inline(m: re.Match) -> str:
            inner = m.group(1)
            if "|" in inner:
                raw_target, label = inner.split("|", 1)
                raw_target, label = raw_target.strip(), label.strip()
            else:
                raw_target = inner.strip()
                label = raw_target
            kind, target, err = resolver.resolve(raw_target)
            if err or not target:
                errors.append(ValidationError(guide_rel, line_no, f"inline:{raw_target}", err or "unresolved"))
                return m.group(0)
            if kind == "symbol":
                linked_symbols.add(target)
                return f"[`{label}`](#/symbol/{target})"
            return f"[`{label}`](#/file/{target})"

        processed = _process_prose_images(
            raw,
            resolved_arch_root,
            guide_path.parent,
            guide_rel,
            line_no,
            errors,
            referenced_media,
        )
        processed = INLINE_REF_RE.sub(repl_inline, processed)
        md_buf.append(processed)
        i += 1

    flush_md()

    if errors:
        return None, errors

    slug = guide_path.stem
    guide_obj = {
        "schemaVersion": SCHEMA_VERSION,
        "slug": slug,
        "sourcePath": guide_rel,
        "title": meta["title"],
        "summary": meta["summary"],
        "audience": meta.get("audience", []),
        "pipelineTest": bool(meta.get("pipeline_test", False)),
        "dependsOn": meta.get("depends_on", []),
        "symbols": front_symbols,
        "linkedSymbols": sorted(linked_symbols),
        "mediaFiles": sorted(referenced_media),
        "blocks": blocks,
    }
    return guide_obj, []


def build_and_validate_guides(
    repo_root: Path,
    symbols: dict[str, dict],
    files: dict[str, object],
    guides_dir: Path | None = None,
) -> tuple[dict, list[ValidationError]]:
    """Compile and validate all Markdown guides under docs/architecture/."""
    gdir = guides_dir or (repo_root / "docs" / "architecture")
    resolver = AnchorResolver(symbols, files)
    all_errors: list[ValidationError] = []
    compiled: list[dict] = []
    frame_bundles: dict[str, dict] = {}

    if gdir.is_dir():
        for md_file in sorted(gdir.glob("*.md"), key=lambda p: p.name.lower()):
            if md_file.name.lower() in IGNORED_DOCS:
                continue
            guide, errs = parse_and_validate_guide(
                repo_root,
                md_file,
                resolver,
                arch_root=gdir,
                frame_bundles=frame_bundles,
            )
            all_errors.extend(errs)
            if guide is not None:
                compiled.append(guide)

    # Validate depends_on references between guides
    slugs = {g["slug"] for g in compiled}
    for g in compiled:
        for dep in g.get("dependsOn", []):
            if dep not in slugs:
                all_errors.append(
                    ValidationError(g["sourcePath"], 1, "front-matter:depends_on", f"unknown guide slug '{dep}'")
                )

    all_media: set[str] = set()
    for g in compiled:
        all_media.update(g.get("mediaFiles", []))

    index = {
        "schemaVersion": SCHEMA_VERSION,
        "guides": [
            {
                "slug": g["slug"],
                "title": g["title"],
                "summary": g["summary"],
                "audience": g["audience"],
                "pipelineTest": g["pipelineTest"],
                "dependsOn": g["dependsOn"],
                "symbolCount": len(g["linkedSymbols"]),
                "symbols": [x["name"] for x in g["symbols"][:8]],
            }
            for g in compiled
        ],
    }
    return {
        "index": index,
        "guides": compiled,
        "guidesDir": str(gdir),
        "mediaFiles": sorted(all_media),
        "frameBundles": frame_bundles,
    }, all_errors
