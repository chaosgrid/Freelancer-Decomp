"""Mechanical extraction of INI section and key names read by the codebase.

Covers both parsers used in the game:
1. INI_Reader (Common.dll): IsHeader("..."), FindHeader("..."), IsValue("...")
2. DACOM IProfileParser: OpenSection("..."), GetString(..., "...", ...)

Attributes each read to its enclosing function (from the libclang symbol model) and
attempts to detect the destination member or setter when the following statements show
it plainly. All output is explicitly flagged as mechanically extracted.
"""

from __future__ import annotations

import re
from collections import defaultdict
from pathlib import Path

from .projects import FileRecord

INI_HEADER_RE = re.compile(r'(?:->|\.)\s*(?:IsHeader|FindHeader)\s*\(\s*"([^"]+)"\s*\)')
INI_VALUE_RE = re.compile(r'(?:->|\.)\s*IsValue\s*\(\s*"([^"]+)"\s*\)')
DACOM_SECTION_RE = re.compile(r'(?:->|\.)\s*(?:OpenSection|CreateSection)\s*\(\s*"([^"]+)"')
DACOM_KEY_RE = re.compile(r'(?:->|\.)\s*(?:GetString|ReadKeyValue)\s*\([^,]+,\s*"([^"]+)"')

TABLE_HEADER_RE = re.compile(r'(?:->|\.)\s*(?:IsHeader|FindHeader)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\[')
NEGATED_HEADER_RE = re.compile(
    r'!\s*(?:[A-Za-z_][A-Za-z0-9_]*\s*(?:->|\.)\s*)?(?:IsHeader|FindHeader|OpenSection|CreateSection)\s*\('
)
ANY_SECTION_CALL_RE = re.compile(
    r'(?:->|\.)\s*(?:IsHeader|FindHeader|OpenSection|CreateSection)\s*\(\s*"([^"]+)"'
)
CALL_SITE_RE = re.compile(r'(?:([A-Za-z_][A-Za-z0-9_]*)\s*(?:->|\.)\s*)?\b([A-Za-z_][A-Za-z0-9_:]*)\s*\(')
CLASS_INST_CAST_RE = re.compile(
    r'\bnew\s+(?:[A-Za-z_][A-Za-z0-9_]*::)*([A-Z][A-Za-z0-9_]*)\b|'
    r'(?:static_cast|dynamic_cast|reinterpret_cast)\s*<\s*(?:const\s+)?(?:[A-Za-z_][A-Za-z0-9_]*::)*([A-Z][A-Za-z0-9_]*)\s*\*?\s*>'
)
LOCAL_VAR_RE = re.compile(
    r'^\s*(?:const\s+)?(?:[A-Za-z_][A-Za-z0-9_]*::)*([A-Z][A-Za-z0-9_]*)\s*(?:\*|&|\s)\s*(?:const\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*(?:[=;(,\[]|$)'
)
FACTORY_DECL_RE = re.compile(
    r'\b[A-Za-z_]*[Ff]actory\s*<\s*([A-Za-z_][A-Za-z0-9_]*)\s*>\s*[A-Za-z_][A-Za-z0-9_]*\s*\(\s*"([^"]+)"\s*\)'
)
TYPED_FACTORY_DECL_RE = re.compile(
    r'\b([A-Za-z_][A-Za-z0-9_]*)Factory\s+[A-Za-z_][A-Za-z0-9_]*\s*\(\s*"([^"]+)"\s*\)'
)
STRING_LITERAL_RE = re.compile(r'"(?:\\.|[^"\\])*"')

_IGNORED_CALL_NAMES = {
    "if", "while", "for", "switch", "return", "sizeof", "alignof", "decltype",
    "static_cast", "dynamic_cast", "reinterpret_cast", "const_cast",
    "IsHeader", "FindHeader", "OpenSection", "CreateSection",
    "IsValue", "IsValueEmpty", "ReadValue", "ReadHeader", "Reset", "GetState", "SetState",
    "GetValueString", "GetValueFloat", "GetValueInt", "GetValueBool", "GetValueVector",
    "CreateID", "StringAlloc", "FDUMP", "g_Fdump", "SinglePlayer", "Clear", "IsEmpty",
    "push_back", "insert", "find", "begin", "end", "size", "empty", "back", "front",
}

_GENERIC_READ_METHODS = {
    "Read", "Load", "ParseValue", "ParseINI", "ReadINI", "LoadValue", "Parse", "Create",
}

# Heuristic assignment / setter detection right after an IsValue("key") check
ASSIGN_MEMBER_RE = re.compile(
    r"\b(?:(?:this\s*->|[A-Za-z_][A-Za-z0-9_]*\s*(?:->|\.))?(m_[A-Za-z0-9_]+)|"
    r"(?:this|[A-Za-z_][A-Za-z0-9_]*)\s*(?:->|\.)\s*([A-Z][A-Za-z0-9_]*))\s*="
)
SETTER_CALL_RE = re.compile(r"(?:->|\.)\s*(Set[A-Z][A-Za-z0-9_]*|Add[A-Z][A-Za-z0-9_]*)\s*\(")


def _strip_comments(line: str) -> str:
    idx = line.find("//")
    return line[:idx] if idx >= 0 else line


def _detect_target_member(lines: list[str], line_idx: int) -> str | None:
    """Look at the next few statements after an IsValue(...) line for a plain member store."""
    window = []
    brace_depth = 0
    started = False
    for j in range(line_idx, min(len(lines), line_idx + 8)):
        clean = _strip_comments(lines[j])
        if j > line_idx and (INI_VALUE_RE.search(clean) or INI_HEADER_RE.search(clean)):
            break
        window.append(clean)
        if "{" in clean:
            started = True
        brace_depth += clean.count("{") - clean.count("}")
        if started and brace_depth <= 0:
            break
        if not started and j > line_idx and ";" in clean:
            break

    snippet = " ".join(window)
    # Remove the `if (...IsValue("..."))` condition itself before searching for target
    m_val = INI_VALUE_RE.search(snippet)
    if m_val:
        after = snippet[m_val.end():]
        # Skip closing paren of the if condition
        p = after.find(")")
        if p >= 0:
            after = after[p + 1:]
    else:
        after = snippet

    m = ASSIGN_MEMBER_RE.search(after)
    if m:
        return m.group(1) or m.group(2)
    m2 = SETTER_CALL_RE.search(after)
    if m2:
        return m2.group(1) + "(...)"
    return None


def _find_enclosing_fn(file_fns: list[dict], line_1based: int) -> dict | None:
    best = None
    best_span = 1 << 30
    for fn in file_fns:
        a, b = fn["start"], fn["end"]
        if a <= line_1based <= b:
            span = b - a
            if span < best_span:
                best = fn
                best_span = span
    return best


def extract_ini_keys_from_text(
    rel_path: str,
    module: str,
    text: str,
    file_fns: list[dict],
) -> list[dict]:
    """Extract INI section and key reads from a single source file's text."""
    lines = text.splitlines()
    entries: list[dict] = []

    current_section: str | None = None
    current_section_fn: str | None = None
    current_dacom_section: str | None = None
    current_dacom_fn: str | None = None

    for idx, raw_line in enumerate(lines):
        line_no = idx + 1
        clean = _strip_comments(raw_line)
        if not clean.strip():
            continue

        fn = _find_enclosing_fn(file_fns, line_no)
        fn_id = fn["symbolId"] if fn else None
        fn_name = fn["name"] if fn else None

        if fn_id != current_section_fn:
            current_section = None
            current_section_fn = fn_id
        if fn_id != current_dacom_fn:
            current_dacom_section = None
            current_dacom_fn = fn_id

        for m in INI_HEADER_RE.finditer(clean):
            sec = m.group(1)
            current_section = sec
            entries.append(
                {
                    "kind": "section",
                    "parser": "INI_Reader",
                    "section": sec,
                    "sectionInferred": False,
                    "key": None,
                    "module": module,
                    "file": rel_path,
                    "line": line_no,
                    "functionId": fn_id,
                    "functionName": fn_name,
                    "targetMember": None,
                }
            )

        for m in INI_VALUE_RE.finditer(clean):
            key = m.group(1)
            target = _detect_target_member(lines, idx)
            entries.append(
                {
                    "kind": "key",
                    "parser": "INI_Reader",
                    "section": current_section,
                    "sectionInferred": False,
                    "key": key,
                    "module": module,
                    "file": rel_path,
                    "line": line_no,
                    "functionId": fn_id,
                    "functionName": fn_name,
                    "targetMember": target,
                }
            )

        for m in DACOM_SECTION_RE.finditer(clean):
            sec = m.group(1)
            current_dacom_section = sec
            entries.append(
                {
                    "kind": "section",
                    "parser": "IProfileParser",
                    "section": sec,
                    "sectionInferred": False,
                    "key": None,
                    "module": module,
                    "file": rel_path,
                    "line": line_no,
                    "functionId": fn_id,
                    "functionName": fn_name,
                    "targetMember": None,
                }
            )

        for m in DACOM_KEY_RE.finditer(clean):
            key = m.group(1)
            entries.append(
                {
                    "kind": "key",
                    "parser": "IProfileParser",
                    "section": current_dacom_section,
                    "sectionInferred": False,
                    "key": key,
                    "module": module,
                    "file": rel_path,
                    "line": line_no,
                    "functionId": fn_id,
                    "functionName": fn_name,
                    "targetMember": None,
                }
            )

    # Extract section tables passed to IsHeader(table[idx].Field)
    if TABLE_HEADER_RE.search(text):
        seen_secs = {e["section"] for e in entries if e["kind"] == "section" and e["section"]}
        for table_name in sorted(set(TABLE_HEADER_RE.findall(text))):
            m_tbl = re.search(
                rf"\b{re.escape(table_name)}\s*\[\s*\]\s*=\s*\{{(.*?)\}};",
                text,
                re.DOTALL,
            )
            if not m_tbl:
                continue
            start_line_base = text[: m_tbl.start(1)].count("\n") + 1
            for row_m in re.finditer(r'\{\s*"([^"]+)"\s*,', m_tbl.group(1)):
                sec = row_m.group(1)
                if sec in seen_secs:
                    continue
                seen_secs.add(sec)
                row_line = start_line_base + m_tbl.group(1)[: row_m.start()].count("\n")
                fn = _find_enclosing_fn(file_fns, row_line)
                entries.append(
                    {
                        "kind": "section",
                        "parser": "INI_Reader",
                        "section": sec,
                        "sectionInferred": False,
                        "key": None,
                        "module": module,
                        "file": rel_path,
                        "line": row_line,
                        "functionId": fn["symbolId"] if fn else None,
                        "functionName": fn["name"] if fn else None,
                        "targetMember": None,
                    }
                )

    return entries


def _strip_strings(line: str) -> str:
    return STRING_LITERAL_RE.sub('""', line)


def _extract_table_class_hints(text: str) -> dict[str, set[tuple[str, ...]]]:
    """Detect enum-keyed section tables paired with a switch constructing C<Name> classes."""
    hints: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    for table_name in set(TABLE_HEADER_RE.findall(text)):
        m_tbl = re.search(
            rf"\b{re.escape(table_name)}\s*\[\s*\]\s*=\s*\{{(.*?)\}};",
            text,
            re.DOTALL,
        )
        if not m_tbl:
            continue
        tag_to_sec: dict[str, str] = {}
        for sec, raw_tag in re.findall(r'\{\s*"([^"]+)"\s*,\s*([A-Za-z_][A-Za-z0-9_:]*)\s*\}', m_tbl.group(1)):
            tag_to_sec[raw_tag.rsplit("::", 1)[-1]] = sec
        if not tag_to_sec:
            continue
        for case_m in re.finditer(
            r"\bcase\s+(?:[A-Za-z_][A-Za-z0-9_]*::)*([A-Za-z_][A-Za-z0-9_]*)\s*:[^\n;{}]*\bnew\s+(?:[A-Za-z_][A-Za-z0-9_]*::)*([A-Z][A-Za-z0-9_]*)\b",
            text,
        ):
            tag_short, cls_name = case_m.group(1), case_m.group(2)
            sec = tag_to_sec.get(tag_short)
            if sec:
                hints[cls_name].add((sec,))
    return hints


def _match_class_stem_to_section(
    fn_name: str,
    known_ini_sections: dict[str, str],
) -> str | None:
    """Match <Namespace>::C<Stem>Archetype::Read (or C<Stem>::Read/Load) to a known section."""
    if "::" not in fn_name or not known_ini_sections:
        return None
    parts = fn_name.split("::")
    method = parts[-1]
    if method not in _GENERIC_READ_METHODS:
        return None
    cls_name = parts[-2]

    candidates = [cls_name]
    for suffix in ("EquipArchetype", "Archetype"):
        if cls_name.endswith(suffix) and len(cls_name) > len(suffix):
            candidates.append(cls_name[: -len(suffix)])

    expanded: list[str] = []
    for cand in candidates:
        expanded.append(cand)
        for prefix in ("CCliEQ", "CCli", "C"):
            if cand.startswith(prefix) and len(cand) > len(prefix) and cand[len(prefix)].isupper():
                expanded.append(cand[len(prefix) :])

    for stem in expanded:
        hit = known_ini_sections.get(stem.lower())
        if hit:
            return hit
    return None


def _pick_unambiguous_section(sec_tuples: set[tuple[str, ...]]) -> str | None:
    non_empty = {t for t in sec_tuples if t}
    if not non_empty:
        return None
    if len(non_empty) == 1:
        return next(iter(non_empty))[0]
    firsts = {t[0] for t in non_empty}
    if len(firsts) == 1:
        return next(iter(firsts))
    return None


def _scan_function_section_calls(
    lines: list[str],
    start_1based: int,
    end_1based: int,
    enclosing_fn_name: str | None,
    enclosing_class: str | None,
    class_fields: dict[str, dict[str, str]],
    fn_kind_by_qname: dict[str, str],
    free_calls: dict[str, set[tuple[str, ...]]],
    method_calls: dict[tuple[str, str], set[tuple[str, ...]]],
    resolved_fn_calls: dict[str, set[tuple[str, ...]]],
    class_section_hints: dict[str, set[tuple[str, ...]]],
    out_calls: dict[str, list[tuple[str, str | None]]],
) -> None:
    """Collect function/method calls and class instantiations active inside IsHeader branches."""
    brace_depth = 0
    local_vars: dict[str, str] = {}
    scope_stack: list[dict] = []
    pending_branch: dict | None = None
    in_block_comment = False

    for line_idx in range(max(0, start_1based - 1), min(len(lines), end_1based)):
        raw = lines[line_idx]
        clean = _strip_comments(raw)
        if in_block_comment:
            end_c = clean.find("*/")
            if end_c < 0:
                continue
            clean = clean[end_c + 2 :]
            in_block_comment = False
        while "/*" in clean:
            b_start = clean.find("/*")
            b_end = clean.find("*/", b_start + 2)
            if b_end >= 0:
                clean = clean[:b_start] + " " + clean[b_end + 2 :]
            else:
                clean = clean[:b_start]
                in_block_comment = True
                break

        stripped = clean.strip()
        if not stripped:
            continue

        clean_nostr = _strip_strings(clean)

        # Track local variable type hints within the function
        m_var = LOCAL_VAR_RE.match(clean_nostr)
        if m_var:
            v_type, v_name = m_var.group(1), m_var.group(2)
            if v_name not in ("if", "else", "for", "while", "return", "new"):
                local_vars[v_name] = v_type

        # Detect new section-header branches (`if (IsHeader("Sec"))` or `if (!IsHeader("Sec")) continue;`)
        sec_matches = ANY_SECTION_CALL_RE.findall(clean)
        if sec_matches:
            is_guard = bool(NEGATED_HEADER_RE.search(clean))
            # Count parentheses on the condition line starting from `if` (or line start)
            cond_slice = clean_nostr[clean_nostr.find("if") :] if "if" in clean_nostr else clean_nostr
            paren_bal = cond_slice.count("(") - cond_slice.count(")")
            pending_branch = {
                "depth": brace_depth,
                "sections": list(dict.fromkeys(sec_matches)),
                "is_guard": is_guard,
                "saw_guard_exit": any(kw in clean_nostr for kw in ("continue;", "return", "break;")),
                "cond_open": paren_bal > 0,
                "paren_bal": paren_bal,
                "is_else": stripped.startswith("else"),
            }
            # After `if (...)` opens `{` on the same line, promote immediately
            after_cond = ""
            if not pending_branch["cond_open"]:
                close_pos = clean_nostr.rfind(")")
                if close_pos >= 0:
                    after_cond = clean_nostr[close_pos + 1 :]
        elif pending_branch is not None and pending_branch["cond_open"]:
            pending_branch["paren_bal"] += clean_nostr.count("(") - clean_nostr.count(")")
            if pending_branch["paren_bal"] <= 0:
                pending_branch["cond_open"] = False
            after_cond = clean_nostr
        else:
            after_cond = clean_nostr

        if pending_branch is not None and pending_branch["is_guard"] and not pending_branch["cond_open"]:
            if any(kw in clean_nostr for kw in ("continue", "return", "break")):
                pending_branch["saw_guard_exit"] = True

        # Determine active sections on this line before updating brace_depth
        active_secs: list[str] = []
        if pending_branch is not None and not pending_branch["cond_open"] and not pending_branch["is_guard"]:
            active_secs = pending_branch["sections"]
        elif scope_stack:
            active_secs = scope_stack[-1]["sections"]

        # Record calls & class instantiations/casts
        line_calls: list[tuple[str | None, str]] = []
        for cm in CALL_SITE_RE.finditer(clean_nostr):
            recv, callee = cm.group(1), cm.group(2)
            if callee in _IGNORED_CALL_NAMES:
                continue
            # Also detect `ClassName varName(reader);` constructor declarations
            line_calls.append((recv, callee))

        # Capture constructor stack variables like `EncounterFormation formation(reader);`
        if active_secs:
            for cm_ctor in re.finditer(
                r"\b([A-Z][A-Za-z0-9_]*)\s+[A-Za-z_][A-Za-z0-9_]*\s*\(",
                clean_nostr,
            ):
                cls_n = cm_ctor.group(1)
                class_section_hints[cls_n].add(tuple(active_secs))

            for cm_cls in CLASS_INST_CAST_RE.finditer(clean_nostr):
                cls_n = cm_cls.group(1) or cm_cls.group(2)
                if cls_n:
                    class_section_hints[cls_n].add(tuple(active_secs))

        for recv, callee in line_calls:
            resolved_recv_cls = None
            if recv:
                resolved_recv_cls = local_vars.get(recv)
                if resolved_recv_cls is None and enclosing_class:
                    resolved_recv_cls = class_fields.get(enclosing_class, {}).get(recv)
            elif enclosing_class and f"{enclosing_class}::{callee}" in fn_kind_by_qname:
                resolved_recv_cls = enclosing_class

            if enclosing_fn_name:
                target_label = f"{resolved_recv_cls}::{callee}" if resolved_recv_cls else callee
                out_calls[enclosing_fn_name].append((target_label, recv))

            if active_secs:
                sec_tup = tuple(active_secs)
                if recv:
                    method_calls[(callee, recv)].add(sec_tup)
                    if resolved_recv_cls:
                        resolved_fn_calls[f"{resolved_recv_cls}::{callee}"].add(sec_tup)
                else:
                    if enclosing_class and f"{enclosing_class}::{callee}" in fn_kind_by_qname:
                        resolved_fn_calls[f"{enclosing_class}::{callee}"].add(sec_tup)
                    else:
                        free_calls[callee].add(sec_tup)
                        if "::" in callee:
                            resolved_fn_calls[callee].add(sec_tup)

        # Update brace depth and pending/active branch scopes
        open_b = clean_nostr.count("{")
        close_b = clean_nostr.count("}")
        brace_depth += open_b - close_b

        if pending_branch is not None and not pending_branch["cond_open"]:
            if pending_branch["is_guard"]:
                if brace_depth <= pending_branch["depth"] and (";" in after_cond or close_b > 0):
                    if pending_branch["saw_guard_exit"]:
                        # Replace any previous guard at this depth
                        while scope_stack and scope_stack[-1]["is_guard"] and scope_stack[-1]["depth"] >= brace_depth:
                            scope_stack.pop()
                        scope_stack.append(
                            {
                                "depth": brace_depth,
                                "sections": pending_branch["sections"],
                                "is_guard": True,
                            }
                        )
                    pending_branch = None
            else:
                if open_b > 0:
                    scope_stack.append(
                        {
                            "depth": brace_depth,
                            "sections": pending_branch["sections"],
                            "is_guard": False,
                        }
                    )
                    pending_branch = None
                elif ";" in after_cond and not sec_matches:
                    pending_branch = None
                elif ";" in after_cond and sec_matches:
                    # Single-line `if (IsHeader("Foo")) Bar();` already processed on this line
                    pending_branch = None

        while scope_stack and brace_depth < scope_stack[-1]["depth"]:
            scope_stack.pop()


def _propagate_ini_sections(
    all_entries: list[dict],
    file_texts: dict[str, str],
    fns_by_file: dict[str, list[dict]],
    symbols: dict[str, dict],
) -> None:
    """Second pass: propagate [Section] context to helper functions and archetype Read methods."""
    known_ini_sections: dict[str, str] = {}
    for e in all_entries:
        if e["parser"] == "INI_Reader" and e["section"]:
            known_ini_sections.setdefault(e["section"].lower(), e["section"])

    target_fns = {
        e["functionName"]
        for e in all_entries
        if e["kind"] == "key" and e["section"] is None and e["functionName"]
    }
    if not target_fns:
        return

    fn_kind_by_qname: dict[str, str] = {}
    class_fields: dict[str, dict[str, str]] = {}
    for sym in symbols.values():
        k = sym["kind"]
        if k in ("function", "method", "ctor", "dtor", "conversion", "function_template"):
            fn_kind_by_qname[sym["qualifiedName"]] = k
        elif k in ("class", "struct", "union", "class_template"):
            fmap: dict[str, str] = {}
            for fld in sym.get("fields", ()):
                raw_t = fld.get("type", "")
                m_t = re.search(r"([A-Za-z_][A-Za-z0-9_]*)\s*(?:\*|&)?$", raw_t.replace("const ", "").strip())
                if m_t:
                    fmap[fld["name"]] = m_t.group(1)
            class_fields[sym["qualifiedName"]] = fmap

    # Short method names that uniquely identify one INI-reading Class::Method
    short_to_qnames: dict[str, set[str]] = defaultdict(set)
    for fn_q in target_fns:
        if "::" in fn_q:
            short_m = fn_q.rsplit("::", 1)[-1]
            if short_m not in _GENERIC_READ_METHODS:
                short_to_qnames[short_m].add(fn_q)
    unique_method_by_short: dict[str, str] = {
        sm: next(iter(qs)) for sm, qs in short_to_qnames.items() if len(qs) == 1
    }

    target_short_names = {fn.rsplit("::", 1)[-1] for fn in target_fns}
    free_calls: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    method_calls: dict[tuple[str, str], set[tuple[str, ...]]] = defaultdict(set)
    resolved_fn_calls: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    class_section_hints: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    out_calls: dict[str, list[tuple[str, str | None]]] = defaultdict(list)

    section_tokens = ("IsHeader", "FindHeader", "OpenSection", "CreateSection")
    for rel_p, text in file_texts.items():
        has_sec = any(tok in text for tok in section_tokens)
        has_factory = "Factory" in text or "factory" in text
        has_helper_call = any(sn in text for sn in target_short_names)
        if not (has_sec or has_factory or has_helper_call):
            continue

        for cls_name, hints in _extract_table_class_hints(text).items():
            class_section_hints[cls_name].update(hints)
        for fm in FACTORY_DECL_RE.finditer(text):
            class_section_hints[fm.group(1)].add((fm.group(2),))
        for fm in TYPED_FACTORY_DECL_RE.finditer(text):
            class_section_hints[fm.group(1)].add((fm.group(2),))

        if not (has_sec or has_helper_call):
            continue

        lines = text.splitlines()
        file_fns = fns_by_file.get(rel_p, [])
        if file_fns:
            for fn in file_fns:
                fn_q = fn["name"]
                enclosing_cls = fn_q.rsplit("::", 1)[0] if ("::" in fn_q and fn["kind"] != "function") else None
                _scan_function_section_calls(
                    lines,
                    fn["start"],
                    fn["end"],
                    fn_q,
                    enclosing_cls,
                    class_fields,
                    fn_kind_by_qname,
                    free_calls,
                    method_calls,
                    resolved_fn_calls,
                    class_section_hints,
                    out_calls,
                )
        else:
            _scan_function_section_calls(
                lines,
                1,
                len(lines),
                None,
                None,
                class_fields,
                fn_kind_by_qname,
                free_calls,
                method_calls,
                resolved_fn_calls,
                class_section_hints,
                out_calls,
            )

    # Track functions that are themselves section dispatchers so 2-hop only expands pure helpers
    dispatcher_fns: set[str] = set()
    for rel_p, text in file_texts.items():
        if not any(tok in text for tok in section_tokens):
            continue
        for fn in fns_by_file.get(rel_p, []):
            seg = "\n".join(text.splitlines()[max(0, fn["start"] - 1) : fn["end"]])
            if any(tok in seg for tok in section_tokens):
                dispatcher_fns.add(fn["name"])

    # Index 1-hop resolved_fn_calls also by short Class::Method suffix (ignoring outer namespaces)
    hop1_resolved: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    for fq, tups in resolved_fn_calls.items():
        hop1_resolved[fq].update(tups)
        if fq.count("::") >= 2:
            hop1_resolved["::".join(fq.split("::")[-2:])].update(tups)
    hop1_free: dict[str, set[tuple[str, ...]]] = {k: set(v) for k, v in free_calls.items()}
    hop1_method_short: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    for (m_short, _recv), tups in method_calls.items():
        hop1_method_short[m_short].update(tups)

    # 2-hop propagation through helper functions/ctors called from a single unambiguous section
    hop2_resolved: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    hop2_free: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    hop2_method_short: dict[str, set[tuple[str, ...]]] = defaultdict(set)
    for caller_fn, callees in out_calls.items():
        if caller_fn in dispatcher_fns:
            continue
        caller_cands = set(hop1_resolved.get(caller_fn, set()))
        if not caller_cands and (fn_kind_by_qname.get(caller_fn) == "function" or "::" not in caller_fn):
            caller_cands |= hop1_free.get(caller_fn.rsplit("::", 1)[-1], set())
        if not caller_cands and "::" in caller_fn:
            c_parts = caller_fn.split("::")
            if len(c_parts) >= 2 and c_parts[-1] == c_parts[-2]:
                caller_cands |= class_section_hints.get(c_parts[-2], set())
        caller_sec = _pick_unambiguous_section(caller_cands)
        if not caller_sec:
            continue
        sec_tup = (caller_sec,)
        for target_label, recv in callees:
            if "::" in target_label:
                hop2_resolved[target_label].add(sec_tup)
                if target_label.count("::") >= 2:
                    hop2_resolved["::".join(target_label.split("::")[-2:])].add(sec_tup)
            elif recv:
                hop2_method_short[target_label].add(sec_tup)
            else:
                hop2_free[target_label].add(sec_tup)

    # Resolve each sectionless key occurrence
    for e in all_entries:
        if e["kind"] != "key" or e["section"] is not None or not e["functionName"]:
            continue
        fn_name = e["functionName"]
        fn_kind = fn_kind_by_qname.get(fn_name, "")
        inferred: str | None = None

        # 1. Exact or namespace-stripped Class::Method / qualified function call under IsHeader
        tail2 = "::".join(fn_name.split("::")[-2:]) if fn_name.count("::") >= 2 else ""
        if fn_name in hop1_resolved:
            inferred = _pick_unambiguous_section(hop1_resolved[fn_name])
        elif tail2 and tail2 in hop1_resolved:
            inferred = _pick_unambiguous_section(hop1_resolved[tail2])

        # 2. Free function (or namespace-scoped free function) 1-hop call sites
        if inferred is None and (fn_kind == "function" or "::" not in fn_name):
            short_fn = fn_name.rsplit("::", 1)[-1]
            inferred = _pick_unambiguous_section(hop1_free.get(short_fn, set()))

        # 3. Class method 1-hop heuristics (unique method name, class construction/cast hints)
        if inferred is None and "::" in fn_name:
            parts = fn_name.split("::")
            short_m = parts[-1]
            cls_name = parts[-2]
            if unique_method_by_short.get(short_m) == fn_name:
                cands = (
                    hop1_method_short.get(short_m, set())
                    | hop1_free.get(short_m, set())
                    | hop2_method_short.get(short_m, set())
                )
                inferred = _pick_unambiguous_section(cands)
            if inferred is None and (short_m in _GENERIC_READ_METHODS or short_m == cls_name):
                inferred = _pick_unambiguous_section(class_section_hints.get(cls_name, set()))

        # 4. 2-hop fallback through unambiguous helper wrappers
        if inferred is None:
            if fn_name in hop2_resolved:
                inferred = _pick_unambiguous_section(hop2_resolved[fn_name])
            elif tail2 and tail2 in hop2_resolved:
                inferred = _pick_unambiguous_section(hop2_resolved[tail2])
            elif fn_kind == "function" or "::" not in fn_name:
                short_fn = fn_name.rsplit("::", 1)[-1]
                inferred = _pick_unambiguous_section(hop2_free.get(short_fn, set()))
            elif "::" in fn_name:
                short_m = fn_name.rsplit("::", 1)[-1]
                if unique_method_by_short.get(short_m) == fn_name:
                    inferred = _pick_unambiguous_section(
                        hop2_method_short.get(short_m, set()) | hop2_free.get(short_m, set())
                    )

        # 5. C<Stem>Archetype / C<Stem>::Read stem matching against known INI_Reader sections
        if inferred is None:
            inferred = _match_class_stem_to_section(fn_name, known_ini_sections)

        if inferred:
            e["section"] = inferred
            e["sectionInferred"] = True


def build_ini_index(
    repo_root: Path,
    files: dict[str, FileRecord],
    symbols: dict[str, dict],
) -> dict:
    """Scan all non-third-party source files and assemble the extracted INI data key index."""
    fns_by_file: dict[str, list[dict]] = {}
    for sym_id, sym in symbols.items():
        if sym["kind"] not in ("function", "method", "ctor", "dtor", "conversion", "function_template"):
            continue
        def_loc = sym.get("definition")
        body = sym.get("body")
        if def_loc and body:
            fns_by_file.setdefault(def_loc["file"], []).append(
                {
                    "symbolId": sym_id,
                    "name": sym["qualifiedName"],
                    "kind": sym["kind"],
                    "start": body[0],
                    "end": body[1],
                }
            )

    file_texts: dict[str, str] = {}
    all_entries: list[dict] = []
    for rel_p, fr in sorted(files.items()):
        if fr.is_third_party:
            continue
        abs_p = repo_root / rel_p
        try:
            text = abs_p.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        file_texts[rel_p] = text
        if not any(tok in text for tok in ("IsHeader", "IsValue", "FindHeader", "OpenSection", "GetString", "ReadKeyValue")):
            continue
        all_entries.extend(extract_ini_keys_from_text(rel_p, fr.module, text, fns_by_file.get(rel_p, [])))

    _propagate_ini_sections(all_entries, file_texts, fns_by_file, symbols)

    # Group by normalized key/section for clean UI display & search
    grouped_keys: dict[str, dict] = {}
    for e in all_entries:
        label = e["key"] if e["kind"] == "key" else f"[{e['section']}]"
        gkey = f"{e['kind']}:{(label or '').lower()}"
        grp = grouped_keys.get(gkey)
        if grp is None:
            grp = grouped_keys[gkey] = {
                "id": gkey,
                "kind": e["kind"],
                "name": label,
                "sections": [],
                "parsers": [],
                "occurrences": [],
            }
        if e["section"] and e["section"] not in grp["sections"]:
            grp["sections"].append(e["section"])
        if e["parser"] not in grp["parsers"]:
            grp["parsers"].append(e["parser"])
        grp["occurrences"].append(
            {
                "section": e["section"],
                "sectionInferred": bool(e.get("sectionInferred", False)),
                "module": e["module"],
                "file": e["file"],
                "line": e["line"],
                "functionId": e["functionId"],
                "functionName": e["functionName"],
                "targetMember": e["targetMember"],
                "parser": e["parser"],
            }
        )

    items = sorted(grouped_keys.values(), key=lambda x: (x["kind"] != "section", x["name"].lower()))
    return {
        "extracted": True,
        "disclaimer": "Mechanically extracted from IsHeader/FindHeader/IsValue and DACOM IProfileParser string literals in C++ source; not hand-curated.",
        "totalOccurrences": len(all_entries),
        "uniqueSections": sum(1 for i in items if i["kind"] == "section"),
        "uniqueKeys": sum(1 for i in items if i["kind"] == "key"),
        "items": items,
    }
