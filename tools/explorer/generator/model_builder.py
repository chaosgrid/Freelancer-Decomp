"""Assemble the versioned, sharded explorer JSON model from libclang + build facts."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import time
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path

from . import SCHEMA_VERSION
from .ini_extract import build_ini_index
from .projects import (
    FileRecord,
    ModuleSpec,
    build_subsystem_tree,
    load_explorer_metadata,
)
from .retail_extract import build_retail_index


class _UnionFind:
    def __init__(self):
        self.parent: dict[str, str] = {}

    def find(self, x: str) -> str:
        p = self.parent
        if x not in p:
            p[x] = x
            return x
        root = x
        while p[root] != root:
            root = p[root]
        while p[x] != root:
            p[x], x = root, p[x]
        return root

    def union(self, a: str, b: str):
        ra, rb = self.find(a), self.find(b)
        if ra != rb:
            self.parent[rb] = ra


def _git_head_short(repo_root: Path) -> str:
    try:
        return subprocess.check_output(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=str(repo_root),
            text=True,
            stderr=subprocess.DEVNULL,
            timeout=5,
        ).strip()
    except Exception:
        return "unknown"


def _parse_loc(loc_str: str) -> tuple[str, int, int]:
    file_part, line_s, col_s = loc_str.rsplit(":", 2)
    return file_part, int(line_s), int(col_s)


def _strip_col(loc_str: str) -> str:
    return loc_str.rsplit(":", 1)[0]


def _is_anonymous_name(name: str) -> bool:
    return not name or name.startswith("(") or "anonymous " in name or "unnamed " in name


_ANON_LOC_RE = re.compile(r"\(((?:anonymous|unnamed)[^()]*?)(?:\s+at\s+[^()]+)?\)")
_INCLUDE_LINE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]', re.MULTILINE)
_RETAIL_HEADER_RE = re.compile(r"^\s*(?://\s*)?Retail:\s*(.+)$")
_RETAIL_ADDR_ONLY_RE = re.compile(r"^0x[0-9a-fA-F]+$")
_RETAIL_SYMBOL_ADDR_RE = re.compile(r"^\s*(?://\s*)?Retail:\s*0x[0-9a-fA-F]+\b")
_DIVIDER_BODY_RE = re.compile(r"^[-=*_~]{3,}$")
_LIST_LINE_RE = re.compile(r"^(?:[-*+]\s|\d+[.)]\s|\+0x[0-9a-fA-F]+)")


def _sanitize_type_spelling(type_str: str) -> str:
    if not type_str:
        return type_str
    return _ANON_LOC_RE.sub(r"<\1>", type_str)


def _join_comment_paragraphs(raw_lines: list[str]) -> str:
    """Join comment lines into clean prose paragraphs separated by blank lines."""
    paragraphs: list[str] = []
    cur: list[str] = []

    def flush():
        if cur:
            paragraphs.append("\n".join(cur))
            cur.clear()

    for ln in raw_lines:
        s = ln.strip()
        if not s or _DIVIDER_BODY_RE.match(s):
            flush()
            continue
        if not cur:
            cur.append(s)
        elif _LIST_LINE_RE.match(s) or _LIST_LINE_RE.match(cur[-1]):
            cur.append(s)
        else:
            cur[-1] = f"{cur[-1]} {s}"
    flush()
    return "\n\n".join(paragraphs).strip()


def extract_file_header_doc(text: str) -> tuple[str, str | None]:
    """Extract leading file docComment and retailOrigin from a source or header file."""
    if not text:
        return "", None
    lines = text.splitlines()
    if not lines:
        return "", None
    lines[0] = lines[0].lstrip("\ufeff")
    first_stripped = lines[0].lstrip()

    comment_lines: list[str] = []
    if first_stripped.startswith("//"):
        for ln in lines:
            st = ln.lstrip()
            if not st.startswith("//"):
                break
            body = st[2:]
            if body.startswith(" "):
                body = body[1:]
            comment_lines.append(body)
    elif first_stripped.startswith("/*"):
        for idx, ln in enumerate(lines[:80]):
            s = ln
            if idx == 0:
                s = s.lstrip()[2:]
            end_pos = s.find("*/")
            if end_pos >= 0:
                s = s[:end_pos]
            s = re.sub(r"^\s*\*+\s?", "", s)
            comment_lines.append(s)
            if end_pos >= 0:
                break
    else:
        return "", None

    if not comment_lines:
        return "", None

    retail_origin: str | None = None
    doc_lines: list[str] = []
    n = len(comment_lines)
    i = 0
    while i < n:
        ln = comment_lines[i]
        m = _RETAIL_HEADER_RE.match(ln)
        if m and retail_origin is None:
            parts = [m.group(1).strip()]
            j = i + 1
            # Join continuation lines of a wrapped Retail origin paragraph when unambiguous.
            while j < n:
                nxt = comment_lines[j].strip()
                if not nxt or _DIVIDER_BODY_RE.match(nxt) or _RETAIL_HEADER_RE.match(nxt):
                    break
                prev_part = parts[-1]
                has_blank_after_para = any(not comment_lines[k].strip() for k in range(j, n))
                if has_blank_after_para and prev_part.endswith("."):
                    break
                if prev_part.endswith(".") and nxt[0:1].isupper():
                    break
                parts.append(nxt)
                j += 1
            joined = " ".join(p for p in parts if p).strip()
            if joined and not _RETAIL_ADDR_ONLY_RE.match(joined):
                retail_origin = joined
            i = j
            continue
        if m:
            i += 1
            continue
        doc_lines.append(ln)
        i += 1

    return _join_comment_paragraphs(doc_lines), retail_origin


def _extract_doc_above_line(lines: list[str], target_line_1based: int) -> str:
    """Extract the comment block immediately above a 1-based source line."""
    if not lines or target_line_1based <= 1:
        return ""
    idx = min(len(lines) - 1, target_line_1based - 2)

    # Step past an immediately preceding template<...> header if present.
    probe = idx
    skipped_template = False
    for _ in range(4):
        if probe < 0:
            break
        st = lines[probe].strip()
        if not st or st.startswith(("//", "/*", "*", "#")) or st.endswith((";", "{", "}", ":")):
            break
        if st.startswith("template"):
            skipped_template = True
            idx = probe - 1
            break
        probe -= 1
    if not skipped_template and idx >= 0 and lines[idx].strip().startswith("template"):
        idx -= 1

    if idx < 0:
        return ""

    raw_comment_lines: list[str] = []
    last_st = lines[idx].rstrip()
    last_lst = lines[idx].lstrip()
    if last_st.endswith("*/") and not last_lst.startswith("//"):
        collected: list[str] = []
        found_open = False
        cur = idx
        while cur >= 0 and len(collected) < 15:
            line = lines[cur]
            collected.append(line)
            if "/*" in line:
                found_open = True
                break
            if cur < idx and (";" in line or "{" in line):
                break
            cur -= 1
        if not found_open:
            return ""
        collected.reverse()
        for k, ln in enumerate(collected):
            s = ln
            if k == 0:
                pos = s.find("/*")
                if pos >= 0:
                    s = s[pos + 2 :]
            if k == len(collected) - 1:
                pos = s.rfind("*/")
                if pos >= 0:
                    s = s[:pos]
            s = re.sub(r"^\s*\*+\s?", "", s)
            raw_comment_lines.append(s)
    elif last_lst.startswith("//"):
        collected = []
        cur = idx
        while cur >= 0 and len(collected) < 12:
            st = lines[cur].lstrip()
            if not st.startswith("//"):
                break
            body = st[2:]
            if body.startswith(" "):
                body = body[1:]
            collected.append(body)
            cur -= 1
        collected.reverse()
        raw_comment_lines = collected
    else:
        return ""

    filtered: list[str] = []
    for ln in raw_comment_lines:
        s = ln.strip()
        if _RETAIL_SYMBOL_ADDR_RE.match(s):
            continue
        if s.startswith(("#include", "#pragma")):
            continue
        if _DIVIDER_BODY_RE.match(s):
            continue
        filtered.append(ln)

    return _join_comment_paragraphs(filtered)


def extract_symbol_doc_comment(
    sym: dict,
    get_lines,
) -> str:
    """Extract docComment above sym's declaration, falling back to its definition."""
    decl = sym.get("declaration")
    if decl and decl.get("file"):
        doc = _extract_doc_above_line(get_lines(decl["file"]), decl["line"])
        if doc:
            return doc
    defn = sym.get("definition")
    if defn and defn.get("file"):
        body = sym.get("body")
        target_line = body[0] if body else defn["line"]
        return _extract_doc_above_line(get_lines(defn["file"]), target_line)
    return ""


def _concise_member_doc(doc: str, limit: int = 300) -> str:
    if not doc:
        return ""
    flat = " ".join(part.strip() for part in doc.splitlines() if part.strip())
    if len(flat) <= limit:
        return flat
    return flat[: limit - 3].rstrip() + "..."


def _resolve_include_candidate(
    repo_root: Path,
    inc_name: str,
    search_dirs: list[Path],
    canonical_file: dict[str, str],
) -> str | None:
    inc_rel = inc_name.replace("\\", "/")
    repo_norm = os.path.normpath(str(repo_root))
    for base_dir in search_dirs:
        cand_norm = os.path.normpath(os.path.join(str(base_dir), inc_rel))
        try:
            rel = os.path.relpath(cand_norm, repo_norm).replace("\\", "/")
        except ValueError:
            continue
        hit = canonical_file.get(rel.lower())
        if hit is not None:
            return hit
    return None


def supplement_static_includes(
    repo_root: Path,
    modules: dict[str, ModuleSpec],
    files: dict[str, FileRecord],
    direct_includes: dict[str, set[str]],
    included_by: dict[str, set[str]],
    referenced_files: set[str] | None = None,
) -> None:
    """Scan source/header files for #include directives missed by `#pragma once` pruning."""
    canonical_file: dict[str, str] = {p.lower(): p for p in files}
    mod_search_dirs: dict[str, list[Path]] = {}
    default_inc = repo_root / "src" / "include"

    def dirs_for_file(rel_p: str, mod_name: str) -> list[Path]:
        base = mod_search_dirs.get(mod_name)
        if base is None:
            base = []
            mod_spec = modules.get(mod_name)
            if mod_spec is not None:
                if mod_spec.tus:
                    for inc_dir in mod_spec.tus[0].include_dirs:
                        p = Path(inc_dir)
                        if not p.is_absolute():
                            p = repo_root / p
                        if p not in base:
                            base.append(p)
                if mod_spec.source_dir:
                    src_p = repo_root / mod_spec.source_dir
                    if src_p not in base:
                        base.append(src_p)
            if default_inc not in base:
                base.append(default_inc)
            mod_search_dirs[mod_name] = base
        return [repo_root / Path(rel_p).parent, *base]

    def scan_file(rel_p: str, fr: FileRecord) -> None:
        abs_p = repo_root / rel_p
        try:
            text = abs_p.read_text(encoding="utf-8", errors="replace")
        except OSError:
            return
        if "#include" not in text and "include" not in text:
            return
        search_dirs = dirs_for_file(rel_p, fr.module)
        for m in _INCLUDE_LINE_RE.finditer(text):
            df = _resolve_include_candidate(repo_root, m.group(1), search_dirs, canonical_file)
            if df and df != rel_p:
                direct_includes[rel_p].add(df)
                included_by[df].add(rel_p)

    # First scan all non-third-party files, then any referenced third-party files.
    for rel_p, fr in files.items():
        if not fr.is_third_party:
            scan_file(rel_p, fr)

    for rel_p, fr in files.items():
        if not fr.is_third_party:
            continue
        if (
            (referenced_files is not None and rel_p in referenced_files)
            or rel_p in included_by
            or rel_p in direct_includes
        ):
            scan_file(rel_p, fr)


def assemble_model(
    repo_root: Path,
    explorer_root: Path,
    modules: dict[str, ModuleSpec],
    files: dict[str, FileRecord],
    tu_results: list[dict],
    clang_stats: dict,
    verbose: bool = True,
) -> dict:
    """Merge per-TU libclang outputs with build/project metadata into the in-memory model."""
    t0 = time.time()
    descriptions, retail_bases, processes = load_explorer_metadata(explorer_root)

    # 1. Collect declarations, USR site signatures, references, bases, and direct includes
    decl_info: dict[tuple[str, str], dict] = {}
    usr_sigs: dict[str, dict[tuple[str, ...], set[str]]] = {}
    ref_store: dict[tuple[str, tuple[str, ...]], set[str]] = {}
    usrinfo: dict[str, tuple[str, str]] = {}
    raw_bases: set[tuple[str, str, str, str, bool, str]] = set()
    direct_includes: dict[str, set[str]] = defaultdict(set)
    included_by: dict[str, set[str]] = defaultdict(set)

    # Case-insensitive canonical path lookup for files in src/
    canonical_file: dict[str, str] = {p.lower(): p for p in files}

    def canon(p: str) -> str:
        return canonical_file.get(p.lower(), p)

    for r in tu_results:
        mod = r["module"]
        for src_f, dst_f in r.get("directIncludes", ()):
            sf, df = canon(src_f), canon(dst_f)
            if sf != df:
                direct_includes[sf].add(df)
                included_by[df].add(sf)

        for d in r.get("decls", ()):
            f, l, c = _parse_loc(d["where"])
            w = f"{canon(f)}:{l}:{c}"
            d_copy = dict(d)
            d_copy["where"] = w
            if d.get("parentLoc"):
                pf, pl, pc = _parse_loc(d["parentLoc"])
                d_copy["parentLoc"] = f"{canon(pf)}:{pl}:{pc}"
            k = (d_copy["key"], w)
            prev = decl_info.get(k)
            if prev is None or (d_copy["definition"] and not prev["definition"]):
                decl_info[k] = d_copy

        for usr, sig_list in r.get("usrsig", ()):
            sig = tuple(f"{canon(_parse_loc(s)[0])}:{_parse_loc(s)[1]}:{_parse_loc(s)[2]}" for s in sig_list)
            usr_sigs.setdefault(usr, {}).setdefault(sig, set()).add(mod)

        for usr, sig_list, wh_list in r.get("refs", ()):
            sig = tuple(f"{canon(_parse_loc(s)[0])}:{_parse_loc(s)[1]}:{_parse_loc(s)[2]}" for s in sig_list)
            norm_wh = [f"{canon(_parse_loc(w)[0])}:{_parse_loc(w)[1]}:{_parse_loc(w)[2]}" for w in wh_list]
            ref_store.setdefault((usr, sig), set()).update(norm_wh)

        for usr, dloc, name in r.get("usrinfo", ()):
            if usr not in usrinfo:
                df, dl, dc = _parse_loc(dloc)
                usrinfo[usr] = (f"{canon(df)}:{dl}:{dc}", name)

        for item in r.get("bases", ()):
            rusr, rloc, busr, bname, is_ext, acc = item
            rf, rl, rc = _parse_loc(rloc)
            raw_bases.add((rusr, f"{canon(rf)}:{rl}:{rc}", busr, bname, bool(is_ext), acc))

    # 2. Union-find over declaration sites per USR to split distinct same-USR entities across modules
    entities: dict[str, dict] = {}
    key_of: dict[tuple[str, str], str] = {}

    for usr, sigmap in usr_sigs.items():
        sigs = [sg for sg in sigmap if sg]
        if not sigs:
            continue
        uf = _UnionFind()
        for sg in sigs:
            for x in sg:
                uf.find(x)
            for x in sg[1:]:
                uf.union(sg[0], x)
        groups: dict[str, set[str]] = {}
        gproj: dict[str, set[str]] = {}
        for sg in sigs:
            root = uf.find(sg[0])
            for x in sg:
                groups.setdefault(uf.find(x), set()).add(x)
            gproj.setdefault(root, set()).update(sigmap[sg])

        if len(groups) > 1:
            def has_def(g: set[str]) -> bool:
                return any(decl_info.get((usr, x), {}).get("definition") for x in g)

            roots = list(groups)
            kind0 = next((decl_info[(usr, x)]["kind"] for g in groups.values() for x in g if (usr, x) in decl_info), "")
            defs = [r_ for r_ in roots if has_def(groups[r_])]
            if kind0 == "namespace":
                defs = roots[:1]
            for r_ in roots:
                if r_ in defs and kind0 != "namespace":
                    continue
                if kind0 == "namespace":
                    target = defs[0] if r_ != defs[0] else None
                elif len(defs) == 1:
                    target = defs[0]
                else:
                    cand = [d_ for d_ in defs if gproj[d_] & gproj[r_]]
                    target = cand[0] if len(cand) == 1 else None
                if target is not None and target != r_:
                    groups[target] |= groups.pop(r_)
                    gproj[target] |= gproj.pop(r_)

        ordered = sorted(groups.values(), key=lambda g: min(g))
        for idx, g in enumerate(ordered):
            ekey = usr if idx == 0 else f"{usr}|e{idx + 1}"
            recs = [decl_info[(usr, x)] for x in sorted(g) if (usr, x) in decl_info]
            if not recs:
                continue
            first = recs[0]
            ent: dict = {
                "ekey": ekey,
                "usr": usr,
                "name": first["name"],
                "kind": first["kind"],
                "parent": first["parent"],
                "parentKind": first["parentKind"],
                "parentUsr": first["parentUsr"],
                "parentLoc": first["parentLoc"],
                "decls": [],
                "declLocs": [],
                "definition": None,
                "body": None,
                "access": None,
                "virtual": False,
                "pureVirtual": False,
                "static": False,
                "const": False,
                "type": "",
                "returnType": "",
                "displayName": "",
                "offset": None,
                "size": None,
                "enumValue": None,
                "overridesRaw": [],
                "basesRaw": [],
                "storage": 0,
                "linkage": 0,
            }
            seen_decl_fl: set[str] = set()
            for rr in recs:
                w = rr["where"]
                f, l, c = _parse_loc(w)
                fl = f"{f}:{l}"
                if fl not in seen_decl_fl:
                    seen_decl_fl.add(fl)
                    ent["decls"].append({"file": f, "line": l, "col": c})
                ent["declLocs"].append(w)
                if rr.get("definition"):
                    # Prefer .cpp definition over inline header if both appear
                    if ent["definition"] is None or (
                        f.lower().endswith((".cpp", ".c")) and not ent["definition"]["file"].lower().endswith((".cpp", ".c"))
                    ):
                        ent["definition"] = {"file": f, "line": l, "col": c}
                        if rr.get("body"):
                            ent["body"] = rr["body"]
                        if rr.get("parentLoc"):
                            ent["parentLoc"] = rr["parentLoc"]
                if rr.get("body") and ent["body"] is None:
                    ent["body"] = rr["body"]
                if rr.get("access") and not ent["access"]:
                    ent["access"] = rr["access"]
                ent["virtual"] = ent["virtual"] or bool(rr.get("virtual"))
                ent["pureVirtual"] = ent["pureVirtual"] or bool(rr.get("pureVirtual"))
                ent["static"] = ent["static"] or bool(rr.get("static"))
                ent["const"] = ent["const"] or bool(rr.get("const"))
                if rr.get("type") and not ent["type"]:
                    ent["type"] = _sanitize_type_spelling(rr["type"])
                if rr.get("returnType") and not ent["returnType"]:
                    ent["returnType"] = _sanitize_type_spelling(rr["returnType"])
                if rr.get("displayName") and not ent["displayName"]:
                    ent["displayName"] = rr["displayName"]
                if rr.get("offset") is not None and ent["offset"] is None:
                    ent["offset"] = rr["offset"]
                if rr.get("size") is not None and ent["size"] is None:
                    ent["size"] = rr["size"]
                if rr.get("enumValue") is not None and ent["enumValue"] is None:
                    ent["enumValue"] = rr["enumValue"]
                for ov in rr.get("overrides", ()):
                    if ov not in ent["overridesRaw"]:
                        ent["overridesRaw"].append(ov)
                ent["storage"] = ent["storage"] or rr.get("storage", 0)
                ent["linkage"] = ent["linkage"] or rr.get("linkage", 0)
                key_of[(usr, w)] = ekey
            entities[ekey] = ent

    # 3. Link parentKey for every entity
    for ekey, ent in entities.items():
        pk = ""
        if ent["parentUsr"]:
            if ent["parentLoc"] and (ent["parentUsr"], ent["parentLoc"]) in key_of:
                pk = key_of[(ent["parentUsr"], ent["parentLoc"])]
            elif ent["parentUsr"] in entities:
                pk = ent["parentUsr"]
        ent["parentKey"] = pk

    # 4. Attach base classes
    for rusr, rloc, busr, bname, is_ext, acc in sorted(raw_bases):
        rk = key_of.get((rusr, rloc)) or (rusr if rusr in entities else None)
        if not rk:
            continue
        bk = busr if busr in entities else ""
        item = [bk, bname, is_ext, acc]
        if item not in entities[rk]["basesRaw"]:
            entities[rk]["basesRaw"].append(item)

    # 5. Map references to entity keys
    by_loc: dict[tuple[str, str], set[str]] = defaultdict(set)
    for ekey, ent in entities.items():
        for w in ent["declLocs"]:
            by_loc[(w, ent["name"])].add(ekey)

    refsets: dict[str, set[str]] = defaultdict(set)
    for (usr, sig), wh in ref_store.items():
        ekey = key_of.get((usr, sig[0])) if sig else None
        if ekey is None:
            info = usrinfo.get(usr)
            if info:
                cand = by_loc.get(info)
                if cand and len(cand) == 1:
                    ekey = next(iter(cand))
        if ekey is not None:
            refsets[ekey].update(wh)

    # 6. Determine owning module & third-party status, and filter unreferenced third-party symbols
    def file_is_tp(path: str) -> bool:
        fr = files.get(path)
        return fr.is_third_party if fr else False

    def file_module(path: str) -> str:
        fr = files.get(path)
        return fr.module if fr else "Common"

    referenced_tp_ekeys: set[str] = set()
    # Mark third-party symbols referenced by non-third-party code or inherited by non-third-party classes
    for ekey, wh in refsets.items():
        for w in wh:
            f, _, _ = _parse_loc(w)
            if not file_is_tp(f):
                referenced_tp_ekeys.add(ekey)
                break
    for ekey, ent in entities.items():
        def_f = ent["definition"]["file"] if ent["definition"] else ent["decls"][0]["file"]
        if not file_is_tp(def_f):
            for bk, _, _, _ in ent["basesRaw"]:
                if bk:
                    referenced_tp_ekeys.add(bk)
    # Also retain parent containers of kept third-party symbols
    extra_parents: set[str] = set()
    for ekey in list(referenced_tp_ekeys):
        cur = entities.get(ekey, {}).get("parentKey", "")
        while cur and cur in entities:
            extra_parents.add(cur)
            cur = entities[cur].get("parentKey", "")
    referenced_tp_ekeys |= extra_parents

    kept_ekeys: set[str] = set()
    for ekey, ent in entities.items():
        if ent["kind"] == "namespace":
            continue  # namespaces are reflected in qualified names, not standalone symbol pages
        # Skip anonymous/unnamed records if any slipped through
        if _is_anonymous_name(ent["name"]):
            continue
        primary_file = ent["definition"]["file"] if ent["definition"] else ent["decls"][0]["file"]
        # Check if any declaration is outside third-party
        is_tp = all(file_is_tp(d["file"]) for d in ent["decls"])
        if is_tp and ekey not in referenced_tp_ekeys:
            continue
        ent["isThirdParty"] = is_tp
        # Choose primary owning module: prefer definition file's module, else first non-tp decl
        if ent["definition"] and not file_is_tp(ent["definition"]["file"]):
            ent["module"] = file_module(ent["definition"]["file"])
        else:
            non_tp = [d["file"] for d in ent["decls"] if not file_is_tp(d["file"])]
            ent["module"] = file_module(non_tp[0] if non_tp else primary_file)
        kept_ekeys.add(ekey)

    # 7. Compute qualified names and stable human-readable symbolIds
    qname_cache: dict[str, str] = {}

    def qualified_name(ekey: str, depth: int = 0) -> str:
        if ekey in qname_cache:
            return qname_cache[ekey]
        if depth > 12 or ekey not in entities:
            return ""
        ent = entities[ekey]
        cur_pk = ent.get("parentKey", "")
        steps = 0
        while cur_pk and cur_pk in entities and _is_anonymous_name(entities[cur_pk]["name"]) and steps < 12:
            cur_pk = entities[cur_pk].get("parentKey", "")
            steps += 1
        if cur_pk and cur_pk in entities:
            pq = qualified_name(cur_pk, depth + 1)
            q = f"{pq}::{ent['name']}" if pq else ent["name"]
        else:
            q = ent["name"]
        qname_cache[ekey] = q
        return q

    by_qname: dict[str, list[str]] = defaultdict(list)
    for ekey in kept_ekeys:
        q = qualified_name(ekey)
        entities[ekey]["qualifiedName"] = q
        by_qname[q].append(ekey)

    ekey_to_symid: dict[str, str] = {}
    for q, ekeys in by_qname.items():
        if len(ekeys) == 1:
            ekey_to_symid[ekeys[0]] = q
            continue
        # Group by module first
        by_mod: dict[str, list[str]] = defaultdict(list)
        for ek in ekeys:
            by_mod[entities[ek]["module"]].append(ek)
        if len(by_mod) == len(ekeys):
            for mod, lst in by_mod.items():
                ekey_to_symid[lst[0]] = f"{mod}::{q}"
        else:
            for mod, lst in by_mod.items():
                lst_sorted = sorted(
                    lst,
                    key=lambda ek: (
                        entities[ek]["declLocs"][0],
                        entities[ek].get("displayName", ""),
                        ek,
                    ),
                )
                prefix = q if len(by_mod) == 1 else f"{mod}::{q}"
                for idx, ek in enumerate(lst_sorted):
                    ekey_to_symid[ek] = prefix if idx == 0 else f"{prefix}#{idx + 1}"

    # 8. Build canonical symbol records
    file_lines_cache: dict[str, list[str]] = {}

    def get_file_lines(rel_path: str) -> list[str]:
        cached = file_lines_cache.get(rel_path)
        if cached is None:
            try:
                cached = (repo_root / rel_path).read_text(encoding="utf-8", errors="replace").splitlines()
            except OSError:
                cached = []
            file_lines_cache[rel_path] = cached
        return cached

    symbols: dict[str, dict] = {}
    for ekey in kept_ekeys:
        ent = entities[ekey]
        sid = ekey_to_symid[ekey]
        cur_pk = ent.get("parentKey", "")
        steps = 0
        while cur_pk and cur_pk in entities and _is_anonymous_name(entities[cur_pk]["name"]) and steps < 12:
            cur_pk = entities[cur_pk].get("parentKey", "")
            steps += 1
        parent_sid = ekey_to_symid.get(cur_pk) if cur_pk in ekey_to_symid else None

        # Choose canonical `declaration`:
        # - For types (class/struct/union/enum/class_template), prefer the header definition
        #   over forward declarations scattered across consumer modules.
        # - For functions/methods/vars, prefer a header in the owning module before any other header.
        hdr_decls = [d for d in ent["decls"] if d["file"].lower().endswith((".h", ".hpp", ".inl"))]
        own_hdr_decls = [d for d in hdr_decls if file_module(d["file"]) == ent["module"]]
        if ent["kind"] in ("class", "struct", "union", "enum", "class_template") and ent["definition"]:
            primary_decl = ent["definition"]
        elif own_hdr_decls:
            primary_decl = own_hdr_decls[0]
        elif hdr_decls:
            primary_decl = hdr_decls[0]
        else:
            primary_decl = ent["decls"][0]

        sym = {
            "id": sid,
            "name": ent["name"],
            "qualifiedName": ent["qualifiedName"],
            "kind": ent["kind"],
            "module": ent["module"],
            "isThirdParty": ent["isThirdParty"],
            "parentId": parent_sid,
            "declaration": primary_decl,
            "definition": ent["definition"],
            "body": ent["body"],
            "access": ent["access"],
            "virtual": ent["virtual"],
            "pureVirtual": ent["pureVirtual"],
            "static": ent["static"],
            "const": ent["const"],
            "type": ent["type"],
            "returnType": ent["returnType"],
            "displayName": ent["displayName"],
            "offset": ent["offset"],
            "size": ent["size"],
            "enumValue": ent["enumValue"],
            "docComment": "",
            "retailAddress": None,
            "bases": [],
            "derived": [],
            "overrides": [],
            "overriddenBy": [],
            "fields": [],
            "methods": [],
            "nestedTypes": [],
            "enumerators": [],
            "usedBy": [],
            "refCount": 0,
            "guides": [],
        }
        sym["docComment"] = extract_symbol_doc_comment(sym, get_file_lines)
        symbols[sid] = sym

    # 9. Populate bases/derived, overrides/overriddenBy, and parent-child members
    usr_to_sids: dict[str, list[str]] = defaultdict(list)
    for ekey in kept_ekeys:
        usr_to_sids[entities[ekey]["usr"]].append(ekey_to_symid[ekey])

    for ekey in kept_ekeys:
        ent = entities[ekey]
        sid = ekey_to_symid[ekey]
        sym = symbols[sid]

        # Bases & derived
        for bk, bname, is_ext, acc in ent["basesRaw"]:
            bsid = ekey_to_symid.get(bk) if bk in ekey_to_symid else None
            sym["bases"].append(
                {
                    "symbolId": bsid,
                    "name": symbols[bsid]["qualifiedName"] if bsid else bname,
                    "module": symbols[bsid]["module"] if bsid else None,
                    "external": is_ext or bsid is None,
                    "access": acc,
                }
            )
            if bsid and bsid in symbols:
                symbols[bsid]["derived"].append(
                    {
                        "symbolId": sid,
                        "name": sym["qualifiedName"],
                        "module": sym["module"],
                    }
                )

        # Overrides & overriddenBy
        for ousr, oclass, oext in ent["overridesRaw"]:
            osids = usr_to_sids.get(ousr, [])
            osid = osids[0] if len(osids) == 1 else (
                next((s for s in osids if symbols[s]["parentId"] and symbols[symbols[s]["parentId"]]["name"] == oclass), osids[0] if osids else None)
            )
            sym["overrides"].append(
                {
                    "symbolId": osid,
                    "name": symbols[osid]["qualifiedName"] if osid else f"{oclass}::{sym['name']}",
                    "module": symbols[osid]["module"] if osid else None,
                    "external": oext or osid is None,
                }
            )
            if osid and osid in symbols:
                symbols[osid]["overriddenBy"].append(
                    {
                        "symbolId": sid,
                        "name": sym["qualifiedName"],
                        "module": sym["module"],
                    }
                )

        # Attach to parent class/struct/enum
        pid = sym["parentId"]
        if pid and pid in symbols:
            parent_sym = symbols[pid]
            k = sym["kind"]
            if k == "field" or (k == "var" and parent_sym["kind"] in ("class", "struct", "union", "class_template")):
                field_entry = {
                    "symbolId": sid,
                    "name": sym["name"],
                    "type": sym["type"],
                    "access": sym["access"] or ("public" if parent_sym["kind"] == "struct" else "private"),
                    "static": k == "var",
                    "offset": sym["offset"],
                    "line": sym["declaration"]["line"],
                }
                field_doc = _concise_member_doc(sym.get("docComment", ""))
                if field_doc:
                    field_entry["doc"] = field_doc
                parent_sym["fields"].append(field_entry)
            elif k in ("method", "ctor", "dtor", "conversion", "function_template"):
                method_entry = {
                    "symbolId": sid,
                    "name": sym["name"],
                    "displayName": sym["displayName"] or sym["name"],
                    "returnType": sym["returnType"],
                    "access": sym["access"] or ("public" if parent_sym["kind"] == "struct" else "private"),
                    "virtual": sym["virtual"],
                    "pureVirtual": sym["pureVirtual"],
                    "static": sym["static"],
                    "const": sym["const"],
                    "kind": k,
                    "definition": sym["definition"],
                    "retailAddress": None,  # filled after retail_extract
                }
                method_doc = _concise_member_doc(sym.get("docComment", ""))
                if method_doc:
                    method_entry["doc"] = method_doc
                parent_sym["methods"].append(method_entry)
            elif k == "enumerator":
                parent_sym["enumerators"].append(
                    {
                        "symbolId": sid,
                        "name": sym["name"],
                        "value": sym["enumValue"],
                        "line": sym["declaration"]["line"],
                    }
                )
            elif k in ("class", "struct", "union", "enum", "typedef", "type_alias", "class_template"):
                parent_sym["nestedTypes"].append(
                    {
                        "symbolId": sid,
                        "name": sym["name"],
                        "kind": k,
                        "access": sym["access"] or ("public" if parent_sym["kind"] == "struct" else "private"),
                    }
                )

    for sym in symbols.values():
        sym["derived"].sort(key=lambda x: (x["module"], x["name"].lower()))
        sym["overriddenBy"].sort(key=lambda x: (x["module"], x["name"].lower()))
        sym["fields"].sort(key=lambda x: (x["offset"] if x["offset"] is not None else 1 << 30, x["line"]))
        sym["methods"].sort(key=lambda x: (x["kind"] != "ctor", x["kind"] != "dtor", x["name"].lower(), x["displayName"]))
        sym["enumerators"].sort(key=lambda x: x["line"])
        sym["nestedTypes"].sort(key=lambda x: x["name"].lower())

    # 10. Attach retail addresses and propagate to parent class method entries
    retail_index = build_retail_index(repo_root, symbols, retail_bases)
    for sym in symbols.values():
        for m in sym["methods"]:
            msym = symbols.get(m["symbolId"])
            if msym and msym.get("retailAddress"):
                m["retailAddress"] = msym["retailAddress"]

    # 11. Build file outlines, clickable spans, symbol usedBy, and cross-module class references
    file_outlines: dict[str, list[dict]] = defaultdict(list)
    file_spans: dict[str, dict[tuple[int, int], tuple[int, str]]] = defaultdict(dict)
    # Cross-module refs: (src_mod, dst_mod) -> {target_class_or_sym_id: count}
    cross_mod_refs: dict[tuple[str, str], dict[str, int]] = defaultdict(lambda: defaultdict(int))

    def top_container_id(sid: str) -> str:
        cur = sid
        visited = 0
        while visited < 8:
            pid = symbols[cur].get("parentId")
            if not pid or pid not in symbols:
                return cur
            if symbols[pid]["kind"] in ("class", "struct", "union", "class_template", "enum"):
                cur = pid
                visited += 1
            else:
                return cur
        return cur

    for ekey in kept_ekeys:
        ent = entities[ekey]
        sid = ekey_to_symid[ekey]
        sym = symbols[sid]
        name_len = len(sym["name"])

        # Add declarations to file outlines & clickable spans
        seen_outline_files: set[str] = set()
        for d in ent["decls"]:
            f, l, c = d["file"], d["line"], d["col"]
            if (l, c) not in file_spans[f]:
                file_spans[f][(l, c)] = (name_len, sid)
            if sym["kind"] in ("class", "struct", "union", "class_template", "enum", "function", "method", "ctor", "dtor", "function_template", "var", "typedef", "type_alias"):
                is_def = bool(sym["definition"] and sym["definition"]["file"] == f and sym["definition"]["line"] == l)
                okey = f"{f}:{l}:{sid}"
                if okey not in seen_outline_files:
                    seen_outline_files.add(okey)
                    file_outlines[f].append(
                        {
                            "symbolId": sid,
                            "name": sym["qualifiedName"],
                            "shortName": sym["name"],
                            "kind": sym["kind"],
                            "line": l,
                            "isDefinition": is_def,
                        }
                    )

        # References to this symbol
        per_file_lines: dict[str, set[int]] = defaultdict(set)
        for w in refsets.get(ekey, ()):
            rf, rl, rc = _parse_loc(w)
            per_file_lines[rf].add(rl)
            if (rl, rc) not in file_spans[rf]:
                file_spans[rf][(rl, rc)] = (name_len, sid)

        used_by = []
        total_refs = 0
        dst_mod = sym["module"]
        target_cid = top_container_id(sid)
        for rf, lset in sorted(per_file_lines.items()):
            smod = file_module(rf)
            cnt = len(lset)
            total_refs += cnt
            used_by.append(
                {
                    "file": rf,
                    "module": smod,
                    "count": cnt,
                    "lines": sorted(lset)[:25],
                }
            )
            if smod != dst_mod and not file_is_tp(rf):
                cross_mod_refs[(smod, dst_mod)][target_cid] += cnt

        used_by.sort(key=lambda x: (-x["count"], x["file"].lower()))
        sym["usedBy"] = used_by
        sym["refCount"] = total_refs

    for f, lst in file_outlines.items():
        lst.sort(key=lambda x: (x["line"], x["name"].lower()))

    # Supplement direct_includes / included_by for headers pruned by `#pragma once`
    referenced_tp = {p for p in file_outlines if file_is_tp(p)} | {p for p in file_spans if file_is_tp(p)}
    supplement_static_includes(repo_root, modules, files, direct_includes, included_by, referenced_tp)
    for src_f in list(direct_includes):
        if src_f not in files:
            direct_includes.pop(src_f, None)
        else:
            direct_includes[src_f] = {dst_f for dst_f in direct_includes[src_f] if dst_f in files}
    for dst_f in list(included_by):
        if dst_f not in files:
            included_by.pop(dst_f, None)
        else:
            included_by[dst_f] = {src_f for src_f in included_by[dst_f] if src_f in files}

    # 12. Build INI data key index
    ini_index = build_ini_index(repo_root, files, symbols)

    # 13. Build per-module summaries, dependencies, and overview
    files_by_module: dict[str, list[FileRecord]] = defaultdict(list)
    for fr in files.values():
        files_by_module[fr.module].append(fr)

    symbols_by_module: dict[str, list[dict]] = defaultdict(list)
    for sym in symbols.values():
        symbols_by_module[sym["module"]].append(sym)

    overview_modules: list[dict] = []
    module_details: dict[str, dict] = {}

    for mod_name, mod in sorted(modules.items(), key=lambda x: x[0].lower()):
        mfiles = sorted(files_by_module.get(mod_name, []), key=lambda x: x.path.lower())
        msyms = symbols_by_module.get(mod_name, [])
        subsystems = build_subsystem_tree(mfiles)

        # Collect outgoing dependencies merged across projectRef, link, runtimeLoad, symbolRef
        out_deps_map: dict[str, dict] = {}

        def ensure_dep(target: str) -> dict:
            d = out_deps_map.get(target)
            if d is None:
                d = out_deps_map[target] = {
                    "target": target,
                    "kinds": [],
                    "symbolRefCount": 0,
                    "topSymbols": [],
                }
            return d

        for t in mod.project_refs:
            d = ensure_dep(t)
            if "projectRef" not in d["kinds"]:
                d["kinds"].append("projectRef")
        for t in mod.link_deps:
            d = ensure_dep(t)
            if "link" not in d["kinds"]:
                d["kinds"].append("link")
        for t in mod.runtime_deps:
            d = ensure_dep(t)
            if "runtimeLoad" not in d["kinds"]:
                d["kinds"].append("runtimeLoad")

        for (smod, dmod), sym_counts in cross_mod_refs.items():
            if smod != mod_name or dmod == mod_name or dmod not in modules:
                continue
            d = ensure_dep(dmod)
            if "symbolRef" not in d["kinds"]:
                d["kinds"].append("symbolRef")
            d["symbolRefCount"] = sum(sym_counts.values())
            top = sorted(sym_counts.items(), key=lambda x: (-x[1], x[0].lower()))[:20]
            d["topSymbols"] = [
                {
                    "symbolId": cid,
                    "name": symbols[cid]["qualifiedName"],
                    "kind": symbols[cid]["kind"],
                    "count": cnt,
                }
                for cid, cnt in top
                if cid in symbols
            ]

        out_deps = sorted(out_deps_map.values(), key=lambda x: x["target"].lower())

        # Collect incoming dependencies
        in_deps_map: dict[str, dict] = {}
        for other_name, other_mod in modules.items():
            if other_name == mod_name:
                continue
            kinds = []
            if mod_name in other_mod.project_refs:
                kinds.append("projectRef")
            if mod_name in other_mod.link_deps:
                kinds.append("link")
            if mod_name in other_mod.runtime_deps:
                kinds.append("runtimeLoad")
            sym_counts = cross_mod_refs.get((other_name, mod_name), {})
            if sym_counts:
                kinds.append("symbolRef")
            if kinds:
                top = sorted(sym_counts.items(), key=lambda x: (-x[1], x[0].lower()))[:20]
                in_deps_map[other_name] = {
                    "source": other_name,
                    "kinds": kinds,
                    "symbolRefCount": sum(sym_counts.values()),
                    "topSymbols": [
                        {
                            "symbolId": cid,
                            "name": symbols[cid]["qualifiedName"],
                            "kind": symbols[cid]["kind"],
                            "count": cnt,
                        }
                        for cid, cnt in top
                        if cid in symbols
                    ],
                }
        in_deps = sorted(in_deps_map.values(), key=lambda x: x["source"].lower())

        # Top referenced classes/types in this module
        type_syms = [s for s in msyms if s["kind"] in ("class", "struct", "union", "class_template", "enum")]
        top_classes = sorted(
            (s for s in type_syms if s["name"] != "LayoutCheck"),
            key=lambda s: (-s["refCount"], s["qualifiedName"].lower()),
        )[:30]

        line_count = sum(f.lines for f in mfiles)
        non_tp_files = [f for f in mfiles if not f.is_third_party]
        retail_info = retail_index["bases"].get(mod_name)

        overview_modules.append(
            {
                "name": mod_name,
                "kind": mod.kind,
                "group": mod.group,
                "summary": mod.summary,
                "projectFile": mod.project_file,
                "sourceDir": mod.source_dir,
                "isThirdParty": mod.is_third_party,
                "isResource": mod.is_resource,
                "fileCount": len(mfiles),
                "lineCount": line_count,
                "tuCount": len(mod.tus),
                "symbolCount": len(msyms),
                "classCount": len(type_syms),
                "retailBinary": retail_info["retailBinary"] if retail_info else None,
                "retailImageBase": retail_info["imageBaseHex"] if retail_info else None,
                "dependencies": [
                    {
                        "target": d["target"],
                        "kinds": d["kinds"],
                        "symbolRefCount": d["symbolRefCount"],
                    }
                    for d in out_deps
                ],
                "dependentCount": len(in_deps),
            }
        )

        # Symbol index summary for module page (top-level types, free functions, globals, enums)
        top_level_syms = [
            {
                "symbolId": s["id"],
                "name": s["qualifiedName"],
                "kind": s["kind"],
                "file": s["declaration"]["file"],
                "line": s["declaration"]["line"],
                "refCount": s["refCount"],
                "methodCount": len(s["methods"]),
                "fieldCount": len(s["fields"]),
                "baseCount": len(s["bases"]),
                "derivedCount": len(s["derived"]),
                "retailAddress": s["retailAddress"],
            }
            for s in msyms
            if s["parentId"] is None or s["kind"] in ("class", "struct", "union", "class_template", "enum")
        ]
        top_level_syms.sort(key=lambda x: (-x["refCount"], x["name"].lower()))

        module_details[mod_name] = {
            "schemaVersion": SCHEMA_VERSION,
            "name": mod_name,
            "kind": mod.kind,
            "group": mod.group,
            "summary": mod.summary,
            "projectFile": mod.project_file,
            "sourceDir": mod.source_dir,
            "isThirdParty": mod.is_third_party,
            "isResource": mod.is_resource,
            "fileCount": len(mfiles),
            "ownFileCount": len(non_tp_files),
            "lineCount": line_count,
            "tuCount": len(mod.tus),
            "symbolCount": len(msyms),
            "retail": retail_info,
            "subsystems": subsystems,
            "files": [
                {
                    "path": f.path,
                    "subsystem": f.subsystem,
                    "lines": f.lines,
                    "isHeader": f.is_header,
                    "isThirdParty": f.is_third_party,
                    "symbolCount": len(file_outlines.get(f.path, [])),
                }
                for f in mfiles
            ],
            "topClasses": [
                {
                    "symbolId": s["id"],
                    "name": s["qualifiedName"],
                    "kind": s["kind"],
                    "refCount": s["refCount"],
                    "file": s["declaration"]["file"],
                    "line": s["declaration"]["line"],
                    "derivedCount": len(s["derived"]),
                    "methodCount": len(s["methods"]),
                }
                for s in top_classes
            ],
            "symbols": top_level_syms,
            "outgoingDeps": out_deps,
            "incomingDeps": in_deps,
        }

    # 14. Build search indices (split into core + members for fast first load)
    search_core: list[dict] = []
    search_members: list[dict] = []

    for m in overview_modules:
        search_core.append(
            {
                "id": f"mod:{m['name']}",
                "kind": "module",
                "name": m["name"],
                "module": m["name"],
                "sub": m["summary"][:120],
                "target": m["name"],
            }
        )

    for fr in sorted(files.values(), key=lambda x: x.path.lower()):
        if fr.is_third_party and fr.path not in file_outlines:
            continue
        search_core.append(
            {
                "id": f"file:{fr.path}",
                "kind": "file",
                "name": Path(fr.path).name,
                "module": fr.module,
                "sub": fr.path,
                "target": fr.path,
            }
        )

    for sid, sym in sorted(symbols.items(), key=lambda x: x[0].lower()):
        rec_name = sym["qualifiedName"]
        if "#" in sid and sym.get("displayName") and "(" in sym["displayName"]:
            if "::" in sym["qualifiedName"]:
                rec_name = f"{sym['qualifiedName'].rsplit('::', 1)[0]}::{sym['displayName']}"
            else:
                rec_name = sym["displayName"]
        rec = {
            "id": f"sym:{sid}",
            "kind": sym["kind"],
            "name": rec_name,
            "shortName": sym["name"],
            "module": sym["module"],
            "sub": f"{sym['declaration']['file']}:{sym['declaration']['line']}",
            "target": sid,
        }
        if sym["retailAddress"]:
            rec["retail"] = sym["retailAddress"]
        if sym["kind"] in ("class", "struct", "union", "class_template", "enum") or (
            sym["parentId"] is None and sym["kind"] in ("function", "function_template")
        ):
            search_core.append(rec)
        else:
            search_members.append(rec)

    for item in ini_index["items"]:
        secs = ", ".join(f"[{s}]" for s in item["sections"][:3])
        first_occ = item["occurrences"][0]
        search_core.append(
            {
                "id": f"ini:{item['id']}",
                "kind": "ini_section" if item["kind"] == "section" else "ini_key",
                "name": item["name"],
                "module": first_occ["module"],
                "sub": f"{secs} ({len(item['occurrences'])} ref{'s' if len(item['occurrences']) != 1 else ''})".strip(),
                "target": item["id"],
            }
        )

    # 15. Build symbol -> module map and anchor lookup
    symbol_to_module = {sid: sym["module"] for sid, sym in symbols.items()}

    overview = {
        "schemaVersion": SCHEMA_VERSION,
        "generatedAt": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "gitCommit": _git_head_short(repo_root),
        "stats": {
            "moduleCount": len(overview_modules),
            "fileCount": len(files),
            "lineCount": sum(f.lines for f in files.values()),
            "tuCount": clang_stats.get("totalTus", 0),
            "symbolCount": len(symbols),
            "classCount": sum(1 for s in symbols.values() if s["kind"] in ("class", "struct", "union", "class_template")),
            "functionCount": sum(1 for s in symbols.values() if s["kind"] in ("function", "method", "ctor", "dtor", "conversion", "function_template")),
            "retailTaggedCount": retail_index["totalFunctionsTagged"],
            "iniKeyCount": ini_index["uniqueKeys"],
            "iniSectionCount": ini_index["uniqueSections"],
            "clangErrors": clang_stats.get("totalErrorDiagnostics", 0),
        },
        "groups": descriptions.get("groups", {}),
        "processes": processes.get("processes", []),
        "modules": overview_modules,
    }

    if verbose:
        print(
            f"[model] assembled in {round(time.time() - t0, 2)}s: "
            f"modules={len(overview_modules)}, files={len(files)}, symbols={len(symbols)}, "
            f"retailTagged={retail_index['totalFunctionsTagged']}, iniKeys={ini_index['uniqueKeys']}",
            flush=True,
        )

    return {
        "overview": overview,
        "moduleDetails": module_details,
        "symbols": symbols,
        "symbolToModule": symbol_to_module,
        "fileOutlines": file_outlines,
        "fileSpans": file_spans,
        "directIncludes": direct_includes,
        "includedBy": included_by,
        "retailIndex": retail_index,
        "iniIndex": ini_index,
        "searchCore": search_core,
        "searchMembers": search_members,
    }


def write_model_shards(
    repo_root: Path,
    out_data_dir: Path,
    files: dict[str, FileRecord],
    model: dict,
    guides_bundle: dict | None = None,
    verbose: bool = True,
) -> dict:
    """Write the sharded JSON files for the static web app and return size metrics."""
    t0 = time.time()
    out_data_dir.mkdir(parents=True, exist_ok=True)
    modules_dir = out_data_dir / "modules"
    symbols_dir = out_data_dir / "symbols"
    files_dir = out_data_dir / "files"
    guides_dir = out_data_dir / "guides"
    for d in (modules_dir, symbols_dir, files_dir, guides_dir):
        d.mkdir(parents=True, exist_ok=True)

    def dump_json(path: Path, obj) -> int:
        path.parent.mkdir(parents=True, exist_ok=True)
        txt = json.dumps(obj, separators=(",", ":"), ensure_ascii=False)
        path.write_text(txt, encoding="utf-8")
        return len(txt.encode("utf-8"))

    # Attach guide backlinks to symbols if guides_bundle was provided
    if guides_bundle:
        for g in guides_bundle.get("guides", []):
            slug = g["slug"]
            title = g["title"]
            for sid in g.get("linkedSymbols", []):
                sym = model["symbols"].get(sid)
                if sym is not None:
                    entry = {"slug": slug, "title": title}
                    if entry not in sym["guides"]:
                        sym["guides"].append(entry)

    sizes: dict[str, int] = {}
    sizes["overview.json"] = dump_json(out_data_dir / "overview.json", model["overview"])
    sizes["symbol_map.json"] = dump_json(out_data_dir / "symbol_map.json", model["symbolToModule"])
    sizes["retail_index.json"] = dump_json(out_data_dir / "retail_index.json", model["retailIndex"])
    sizes["ini_index.json"] = dump_json(out_data_dir / "ini_index.json", model["iniIndex"])
    sizes["search_core.json"] = dump_json(out_data_dir / "search_core.json", model["searchCore"])
    sizes["search_members.json"] = dump_json(out_data_dir / "search_members.json", model["searchMembers"])

    mod_bytes = 0
    for mname, mdetail in model["moduleDetails"].items():
        mod_bytes += dump_json(modules_dir / f"{mname}.json", mdetail)
    sizes["modules/*"] = mod_bytes

    # Per-module symbol shards (omit empty/default optional fields for compact wire size)
    def compact_sym(sym: dict) -> dict:
        out = {
            "id": sym["id"],
            "name": sym["name"],
            "qualifiedName": sym["qualifiedName"],
            "kind": sym["kind"],
            "module": sym["module"],
            "declaration": sym["declaration"],
            "refCount": sym["refCount"],
        }
        for k in (
            "isThirdParty", "parentId", "definition", "body", "access",
            "virtual", "pureVirtual", "static", "const", "type", "returnType",
            "displayName", "offset", "size", "enumValue", "docComment", "retailAddress",
            "bases", "derived", "overrides", "overriddenBy", "fields",
            "methods", "nestedTypes", "enumerators", "usedBy", "guides",
        ):
            v = sym.get(k)
            if v not in (None, False, "", [], {}):
                out[k] = v
        return out

    syms_by_mod: dict[str, dict[str, dict]] = defaultdict(dict)
    for sid, sym in model["symbols"].items():
        syms_by_mod[sym["module"]][sid] = compact_sym(sym)
    sym_bytes = 0
    for mname in model["moduleDetails"]:
        sym_bytes += dump_json(symbols_dir / f"{mname}.json", syms_by_mod.get(mname, {}))
    sizes["symbols/*"] = sym_bytes

    # Per-file on-demand source + outline + clickable symbol spans
    file_bytes = 0
    written_files = 0
    for rel_p, fr in files.items():
        abs_p = repo_root / rel_p
        try:
            content = abs_p.read_text(encoding="utf-8", errors="replace")
        except OSError:
            content = ""
        spans_dict = model["fileSpans"].get(rel_p, {})
        spans = [[l, c, length, sid] for (l, c), (length, sid) in sorted(spans_dict.items())]
        file_doc, retail_origin = extract_file_header_doc(content)
        payload = {
            "schemaVersion": SCHEMA_VERSION,
            "path": rel_p,
            "module": fr.module,
            "subsystem": fr.subsystem,
            "lines": fr.lines,
            "isHeader": fr.is_header,
            "isThirdParty": fr.is_third_party,
            "docComment": file_doc,
            "retailOrigin": retail_origin,
            "includes": sorted(model["directIncludes"].get(rel_p, ())),
            "includedBy": sorted(model["includedBy"].get(rel_p, ())),
            "outline": model["fileOutlines"].get(rel_p, []),
            "spans": spans,
            "content": content,
        }
        out_file = files_dir / (rel_p + ".json")
        file_bytes += dump_json(out_file, payload)
        written_files += 1
    sizes["files/*"] = file_bytes

    guide_bytes = 0
    media_bytes = 0
    if guides_bundle is not None:
        guide_bytes += dump_json(guides_dir / "index.json", guides_bundle["index"])
        for g in guides_bundle["guides"]:
            guide_bytes += dump_json(guides_dir / f"{g['slug']}.json", g)

        arch_dir = Path(guides_bundle["guidesDir"]) if guides_bundle.get("guidesDir") else (repo_root / "docs" / "architecture")
        frame_bundles = guides_bundle.get("frameBundles", {})
        for frame_rel, frame_entry in sorted(frame_bundles.items()):
            guide_bytes += dump_json(guides_dir / frame_rel, frame_entry["data"])

        media_rels: set[str] = set(guides_bundle.get("mediaFiles", []))
        for g in guides_bundle["guides"]:
            media_rels.update(g.get("mediaFiles", []))
            for blk in g.get("blocks", []):
                if blk.get("type") == "media" and blk.get("src"):
                    media_rels.add(blk["src"])
                elif blk.get("type") == "frame" and blk.get("src"):
                    frame_entry = frame_bundles.get(blk["src"])
                    if frame_entry:
                        media_rels.update(frame_entry.get("assets", []))
        media_rels -= set(frame_bundles.keys())
        for rel in sorted(media_rels):
            src_media = arch_dir / rel
            if src_media.is_file():
                dst_media = guides_dir / rel
                dst_media.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src_media, dst_media)
                media_bytes += dst_media.stat().st_size
    else:
        guide_bytes += dump_json(guides_dir / "index.json", {"schemaVersion": SCHEMA_VERSION, "guides": []})
    sizes["guides/*"] = guide_bytes
    sizes["guides/media/*"] = media_bytes

    total_bytes = sum(sizes.values())
    if verbose:
        print(
            f"[write] wrote {written_files} file shards + model in {round(time.time() - t0, 2)}s "
            f"(total={total_bytes / (1024 * 1024):.2f} MiB, overview={sizes['overview.json'] / 1024:.1f} KiB, "
            f"search_core={sizes['search_core.json'] / 1024:.1f} KiB)",
            flush=True,
        )
    return {"sizes": sizes, "totalBytes": total_bytes, "writtenFiles": written_files}
