"""Guide parser, anchor resolver, media validator, and build-time validator for docs/architecture/*.md."""

from __future__ import annotations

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
DIRECTIVE_CLOSE_RE = re.compile(r"^:::\s*$")
FENCE_RE = re.compile(r"^```([A-Za-z0-9_-]*)\s*$")
MERMAID_ANCHOR_RE = re.compile(r"^\s*%%\s*anchor\s+([A-Za-z0-9_-]+)\s*(?:->|=|:)\s*(.+?)\s*$")
MERMAID_CLICK_RE = re.compile(r'^\s*click\s+([A-Za-z0-9_-]+)\s+"symbol:([^"]+)"')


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

        for sid, sym in symbols.items():
            q = sym["qualifiedName"]
            self._by_qname.setdefault(q, []).append(sid)
            self._by_mod_qname.setdefault(f"{sym['module']}::{q}", []).append(sid)
            disp = sym.get("displayName")
            if disp:
                # e.g. CShip::SetTarget(unsigned int)
                parent_q = q.rsplit("::", 1)[0] if "::" in q else ""
                full_disp = f"{parent_q}::{disp}" if parent_q else disp
                self._by_display.setdefault(full_disp, []).append(sid)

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


def _validate_media_target(
    arch_root: Path,
    guide_dir: Path,
    raw_target: str,
) -> tuple[str | None, str | None, str | None]:
    """Resolve and validate a relative media target under docs/architecture/."""
    cleaned = raw_target.strip().strip('"').strip("'")
    if not cleaned:
        return None, None, "empty media path"
    if re.match(r"^[A-Za-z][A-Za-z0-9+.-]*://", cleaned) or cleaned.lower().startswith("data:"):
        return None, None, f"external media URL '{cleaned}' is not allowed; store media under docs/architecture/"
    if cleaned.startswith(("/", "\\")) or Path(cleaned).is_absolute() or re.match(r"^[A-Za-z]:", cleaned):
        return None, None, f"media path '{cleaned}' must be relative to docs/architecture/"

    norm_input = cleaned.replace("\\", "/")
    arch_resolved = arch_root.resolve()
    candidate = (guide_dir / norm_input).resolve()
    try:
        norm_rel = candidate.relative_to(arch_resolved).as_posix()
    except ValueError:
        return None, None, f"media path '{cleaned}' escapes docs/architecture/"

    ext = candidate.suffix.lower()
    if ext in IMAGE_EXTENSIONS:
        media_kind = "image"
    elif ext in VIDEO_EXTENSIONS:
        media_kind = "video"
    else:
        return None, None, f"unsupported media extension '{ext or '(none)'}' for '{norm_rel}'"

    if not candidate.is_file():
        return None, None, f"media file '{norm_rel}' not found on disk"

    return norm_rel, media_kind, None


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

            recipe_raw = media_opts.get("recipe", "").strip().strip('"').strip("'")
            recipe_norm: str | None = None
            if recipe_raw:
                if recipe_raw.startswith(("/", "\\")) or Path(recipe_raw).is_absolute():
                    errors.append(
                        ValidationError(
                            guide_rel,
                            start_ln,
                            f"media:{rel_path}",
                            f"recipe path '{recipe_raw}' must be repository-relative",
                        )
                    )
                else:
                    repo_resolved = repo_root.resolve()
                    recipe_candidate = (repo_root / recipe_raw.replace("\\", "/")).resolve()
                    try:
                        recipe_norm = recipe_candidate.relative_to(repo_resolved).as_posix()
                    except ValueError:
                        recipe_norm = None
                        errors.append(
                            ValidationError(
                                guide_rel,
                                start_ln,
                                f"media:{rel_path}",
                                f"recipe path '{recipe_raw}' escapes repository root",
                            )
                        )
                    if recipe_norm is not None and not recipe_candidate.is_file():
                        errors.append(
                            ValidationError(
                                guide_rel,
                                start_ln,
                                f"media:{rel_path}",
                                f"recipe file '{recipe_norm}' not found on disk",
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

    if gdir.is_dir():
        for md_file in sorted(gdir.glob("*.md"), key=lambda p: p.name.lower()):
            if md_file.name.lower() in IGNORED_DOCS:
                continue
            guide, errs = parse_and_validate_guide(repo_root, md_file, resolver, arch_root=gdir)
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
    }, all_errors
