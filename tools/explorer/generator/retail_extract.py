"""Extract retail addresses (`// Retail: 0x...`) and resolve retail address queries."""

from __future__ import annotations

import re
from pathlib import Path

# Strictly match `// Retail: 0x<7-8 hex digits>` (Decision 9: only `// Retail:` form,
# excluding lowercase `// retail: 0x2008` flags/offsets and legacy `FUN_...` comments).
RETAIL_ADDR_RE = re.compile(r"^\s*//\s*Retail:\s*0x([0-9a-fA-F]{7,8})\b")
COMMENT_LINE_RE = re.compile(r"^\s*(?://.*|/\*.*|\*.*|\s*)$")


def extract_retail_address_above(lines: list[str], def_start_line_1based: int) -> int | None:
    """Inspect the comment block directly above a function definition (1-based line).

    Per docs/refactoring.md, the comment block directly above a function carries
    `// Retail: 0x06295fa0` as its last line (allowing blank lines or simple attributes
    immediately before the signature).
    """
    if not lines or def_start_line_1based <= 1:
        return None
    idx = min(len(lines) - 1, def_start_line_1based - 2)  # 0-based line immediately above def_start_line
    scanned = 0
    while idx >= 0 and scanned < 15:
        line = lines[idx]
        m = RETAIL_ADDR_RE.match(line)
        if m:
            addr = int(m.group(1), 16)
            if addr >= 0x00400000:
                return addr
            return None
        # Allow skipping blank lines or other comment lines in the same comment block
        if line.strip() == "" or line.lstrip().startswith("//") or line.lstrip().startswith("/*") or line.lstrip().startswith("*"):
            idx -= 1
            scanned += 1
            continue
        break
    return None


def build_retail_index(
    repo_root: Path,
    symbols: dict[str, dict],
    retail_bases: dict,
) -> dict:
    """Attach retail addresses to function/method definitions and build the lookup index."""
    file_lines_cache: dict[str, list[str]] = {}

    def get_lines(rel_path: str) -> list[str]:
        v = file_lines_cache.get(rel_path)
        if v is None:
            abs_p = repo_root / rel_path
            try:
                v = abs_p.read_text(encoding="utf-8", errors="replace").splitlines()
            except OSError:
                v = []
            file_lines_cache[rel_path] = v
        return v

    by_module: dict[str, list[dict]] = {}
    total_tagged = 0

    for sym_id, sym in symbols.items():
        if sym["kind"] not in ("function", "method", "ctor", "dtor", "conversion", "function_template"):
            continue
        def_loc = sym.get("definition")
        body = sym.get("body")
        if not def_loc:
            continue
        def_file = def_loc["file"]
        start_line = body[0] if body else def_loc["line"]
        if not def_file.lower().endswith((".cpp", ".c")):
            continue
        lines = get_lines(def_file)
        addr = extract_retail_address_above(lines, start_line)
        if addr is None:
            continue
        hex_addr = f"0x{addr:08x}"
        sym["retailAddress"] = hex_addr
        total_tagged += 1
        mod = sym["module"]
        by_module.setdefault(mod, []).append(
            {
                "address": addr,
                "hex": hex_addr,
                "symbolId": sym_id,
                "name": sym["qualifiedName"],
                "file": def_file,
                "line": def_loc["line"],
            }
        )

    for mod, entries in by_module.items():
        entries.sort(key=lambda e: (e["address"], e["name"]))

    bases_out = {}
    for mod, info in retail_bases.get("modules", {}).items():
        bases_out[mod] = {
            "retailBinary": info["retailBinary"],
            "imageBase": int(info["imageBase"], 16),
            "imageBaseHex": info["imageBase"].lower(),
            "end": int(info["end"], 16),
            "endHex": info["end"].lower(),
            "endEstimated": bool(info.get("endEstimated", False)),
            "aliases": [a.lower() for a in info.get("aliases", [])],
        }

    return {
        "totalFunctionsTagged": total_tagged,
        "bases": bases_out,
        "byModule": by_module,
    }


def _find_nearest_le(entries: list[dict], addr: int) -> dict | None:
    """Binary search for the last entry with entry['address'] <= addr."""
    lo, hi = 0, len(entries) - 1
    best = -1
    while lo <= hi:
        mid = (lo + hi) // 2
        if entries[mid]["address"] <= addr:
            best = mid
            lo = mid + 1
        else:
            hi = mid - 1
    return entries[best] if best >= 0 else None


MODULE_OFFSET_RE = re.compile(r"^\s*([A-Za-z0-9_.-]+)\s*\+\s*(?:0x)?([0-9a-fA-F]+)\s*$")
ABS_ADDR_RE = re.compile(r"^\s*(?:0x)?([0-9a-fA-F]{6,8})\s*$")


def resolve_retail_query(query: str, retail_index: dict) -> list[dict]:
    """Resolve an absolute address (`0x06295c40`) or `module+offset` (`Common+0x35c40`).

    Matches by the nearest function start at or below the target address within the same module.
    """
    bases = retail_index.get("bases", {})
    by_module = retail_index.get("byModule", {})

    # Build alias lookup
    alias_to_mod: dict[str, str] = {}
    for mod, info in bases.items():
        alias_to_mod[mod.lower()] = mod
        alias_to_mod[info["retailBinary"].lower()] = mod
        for a in info.get("aliases", []):
            alias_to_mod[a.lower()] = mod

    m = MODULE_OFFSET_RE.match(query)
    if m:
        mod_token = m.group(1).lower()
        offset = int(m.group(2), 16)
        mod = alias_to_mod.get(mod_token)
        if not mod and not mod_token.endswith((".dll", ".exe")):
            mod = alias_to_mod.get(mod_token + ".dll") or alias_to_mod.get(mod_token + ".exe")
        if not mod:
            return []
        base_info = bases[mod]
        target_addr = base_info["imageBase"] + offset
        entries = by_module.get(mod, [])
        hit = _find_nearest_le(entries, target_addr)
        return [
            {
                "module": mod,
                "retailBinary": base_info["retailBinary"],
                "queryAddress": f"0x{target_addr:08x}",
                "offset": f"0x{offset:x}",
                "match": hit,
                "delta": (target_addr - hit["address"]) if hit else None,
                "matchedBy": "function_start",
            }
        ]

    m = ABS_ADDR_RE.match(query)
    if m:
        target_addr = int(m.group(1), 16)
        results = []
        for mod, info in bases.items():
            if info["imageBase"] <= target_addr < info["end"]:
                entries = by_module.get(mod, [])
                hit = _find_nearest_le(entries, target_addr)
                results.append(
                    {
                        "module": mod,
                        "retailBinary": info["retailBinary"],
                        "queryAddress": f"0x{target_addr:08x}",
                        "offset": f"0x{target_addr - info['imageBase']:x}",
                        "match": hit,
                        "delta": (target_addr - hit["address"]) if hit else None,
                        "matchedBy": "function_start",
                    }
                )
        # Prefer modules that actually have a matching function start, smallest delta first
        results.sort(key=lambda r: (r["match"] is None, r["delta"] if r["delta"] is not None else 1 << 30, r["module"]))
        return results

    return []
