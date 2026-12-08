"""Parse src/Freelancer.sln and .vcxproj files to build module, subsystem, and TU metadata."""

from __future__ import annotations

import json
import os
import re
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path

MSBUILD_NS = "{http://schemas.microsoft.com/developer/msbuild/2003}"
EXCLUDED_DIRS = {"obj", ".vs", ".git"}
SOURCE_EXTS = {".cpp", ".c", ".h", ".hpp", ".inl", ".inc"}

# Map src/include/<folder> (case-insensitive) to canonical module name.
INCLUDE_FOLDER_TO_MODULE = {
    "alchemy": "alchemy",
    "common": "Common",
    "content": "Content",
    "dacom": "dacom",
    "dalib": "DALib",
    "deformable2": "Deformable2",
    "engbase": "EngBase",
    "flmaterials": "flmaterials",
    "freelancer": "freelancer",
    "gundll": "gundll",
    "imeui": "imeui",
    "ivp": "Common",
    "luaprofile": "luaprofile",
    "math": "x86math",
    "movie": "movie",
    "port": "Common",
    "readfile": "ReadFile",
    "remoteclient": "RemoteClient",
    "rendcomp": "RendComp",
    "render": "RP9",
    "resources": "resources",
    "rpc": "rpclocal",
    "sdk": "RP9",
    "server": "Server",
    "shading": "Shading",
    "soundmanager": "SoundManager",
    "soundstreamer": "SoundStreamer",
    "system": "system",
    "thorn": "Thorn",
    "x86math": "x86math",
    "ximage": "ximage",
}

CONFIG_TYPE_TO_KIND = {
    "Application": "exe",
    "DynamicLibrary": "dll",
    "StaticLibrary": "lib",
}

RUNTIME_LOAD_EDGES = [
    ("freelancer", "rpclocal"),
    ("freelancer", "RemoteServer"),
    ("freelancer", "ReadFile"),
    ("freelancer", "x86math"),
    ("freelancer", "EngBase"),
    ("freelancer", "system"),
    ("freelancer", "RP9"),
    ("freelancer", "SoundStreamer"),
    ("freelancer", "SoundManager"),
    ("freelancer", "Deformable2"),
    ("freelancer", "Thorn"),
    ("freelancer", "Shading"),
    ("freelancer", "RendComp"),
    ("freelancer", "alchemy"),
    ("freelancer", "ximage"),
    ("freelancer", "flmaterials"),
    ("freelancer", "resources"),
    ("freelancer", "InfoCards"),
    ("freelancer", "MiscText"),
    ("freelancer", "NameResources"),
    ("freelancer", "EquipResources"),
    ("freelancer", "OfferBribeResources"),
    ("freelancer", "MiscTextInfo2"),
    ("FLServer", "ReadFile"),
    ("FLServer", "EngBase"),
    ("FLServer", "x86math"),
    ("FLServer", "RendComp"),
    ("FLServer", "system"),
    ("FLServer", "Thorn"),
    ("FLServer", "RP9"),
    ("FLServer", "Shading"),
    ("Server", "Content"),
    ("rpclocal", "Server"),
    ("DALib", "gundll"),
]


def is_third_party_path(rel_path: str) -> bool:
    """Return True if a repo-relative POSIX path belongs to third-party source."""
    low = rel_path.replace("\\", "/").lower()
    if low.startswith("src/thirdparty/"):
        return True
    if low.startswith("src/include/ivp/") or low.startswith("src/include/sdk/"):
        return True
    if "/lua32/" in low:
        return True
    return False


def to_posix_rel(path: str | Path, root: Path) -> str:
    try:
        return os.path.relpath(os.path.normpath(str(path)), str(root)).replace("\\", "/")
    except ValueError:
        return os.path.normpath(str(path)).replace("\\", "/")


def _cond_ok(elem: ET.Element, config: str) -> bool:
    c = elem.get("Condition")
    return c is None or (f"'{config}|" in c) or (f"=='{config}'" in c)


def _expand_dirs(text: str | None, base: str) -> list[str]:
    out: list[str] = []
    for d in (text or "").split(";"):
        d = d.strip()
        if not d or d.startswith("%("):
            continue
        d = d.replace("$(ProjectDir)", base + os.sep).replace("$(MSBuildThisFileDirectory)", base + os.sep)
        out.append(os.path.normpath(os.path.join(base, d)))
    return out


@dataclass
class TranslationUnitSpec:
    module: str
    path: str          # repo-relative POSIX path
    abs_path: str
    defines: list[str]
    include_dirs: list[str]
    is_third_party: bool


@dataclass
class FileRecord:
    path: str          # repo-relative POSIX path
    module: str
    subsystem: str     # e.g. "Objects", "Client/Space/HUD", "Public Headers", or ""
    lines: int
    size_bytes: int
    is_header: bool
    is_third_party: bool
    tu_modules: list[str] = field(default_factory=list)


@dataclass
class ModuleSpec:
    name: str
    guid: str
    kind: str          # exe | dll | lib
    project_file: str  # repo-relative POSIX path
    source_dir: str    # repo-relative POSIX path
    group: str
    summary: str
    is_third_party: bool
    is_resource: bool
    project_refs: list[str] = field(default_factory=list)
    link_deps: list[str] = field(default_factory=list)
    runtime_deps: list[str] = field(default_factory=list)
    tus: list[TranslationUnitSpec] = field(default_factory=list)
    declared_headers: list[str] = field(default_factory=list)


def load_explorer_metadata(explorer_root: Path) -> tuple[dict, dict, dict]:
    data_dir = explorer_root / "data"
    descriptions = json.loads((data_dir / "module_descriptions.json").read_text(encoding="utf-8"))
    retail_bases = json.loads((data_dir / "retail_bases.json").read_text(encoding="utf-8"))
    processes = json.loads((data_dir / "processes.json").read_text(encoding="utf-8"))
    return descriptions, retail_bases, processes


def parse_solution_projects(repo_root: Path, explorer_root: Path, config: str = "Release") -> tuple[dict[str, ModuleSpec], dict[str, FileRecord]]:
    """Parse src/Freelancer.sln and all .vcxproj files, returning modules and file records."""
    descriptions, _, _ = load_explorer_metadata(explorer_root)
    mod_meta = descriptions.get("modules", {})

    sln_path = repo_root / "src" / "Freelancer.sln"
    sln_text = sln_path.read_text(encoding="utf-8", errors="replace")
    proj_re = re.compile(r'Project\("\{([^}]+)\}"\)\s*=\s*"([^"]+)",\s*"([^"]+)",\s*"\{([^}]+)\}"')

    raw_projects: list[tuple[str, str, str, Path]] = []
    for type_guid, name, rel_path, guid in proj_re.findall(sln_text):
        if type_guid.upper() == "2150E333-8FDC-42A3-9474-1A3956D46DE8":
            continue  # solution folder
        vcx_abs = (repo_root / "src" / rel_path).resolve()
        if vcx_abs.exists():
            raw_projects.append((name, rel_path, guid.upper(), vcx_abs))

    name_by_lower = {name.lower(): name for name, _, _, _ in raw_projects}
    modules: dict[str, ModuleSpec] = {}
    zlib_vendor = str((repo_root / "src" / "ThirdParty" / "zlib" / "vendor").resolve())

    for name, rel_path, guid, vcx_abs in raw_projects:
        tree = ET.parse(str(vcx_abs))
        base = str(vcx_abs.parent)

        cfg_type = "DynamicLibrary"
        for e in tree.iter(MSBUILD_NS + "ConfigurationType"):
            if _cond_ok(e, config) and e.text:
                cfg_type = e.text.strip()
                break
        kind = CONFIG_TYPE_TO_KIND.get(cfg_type, "dll")

        defines = ["WIN32", "_CRT_SECURE_NO_WARNINGS", "_MT", "_DLL", "_ITERATOR_DEBUG_LEVEL=1"]
        if config == "Debug":
            defines = ["WIN32", "_CRT_SECURE_NO_WARNINGS", "_MT", "_DLL", "_DEBUG", "_ITERATOR_DEBUG_LEVEL=2"]
        incs = [str((repo_root / "src" / "include").resolve())]

        mfc = False
        for e in tree.iter(MSBUILD_NS + "UseOfMfc"):
            if _cond_ok(e, config) and (e.text or "").strip().lower() not in ("false", ""):
                mfc = True
        if mfc and "_AFXDLL" not in defines:
            defines.append("_AFXDLL")

        link_deps_set: set[str] = set()
        for grp in tree.iter(MSBUILD_NS + "ItemDefinitionGroup"):
            if not _cond_ok(grp, config):
                continue
            for cl in grp.iter(MSBUILD_NS + "ClCompile"):
                for e in cl.iter(MSBUILD_NS + "PreprocessorDefinitions"):
                    if _cond_ok(e, config):
                        for d in (e.text or "").split(";"):
                            d = d.strip()
                            if d and not d.startswith("%(") and d not in defines:
                                defines.append(d)
                for e in cl.iter(MSBUILD_NS + "AdditionalIncludeDirectories"):
                    if _cond_ok(e, config):
                        for d in _expand_dirs(e.text, base):
                            if d not in incs:
                                incs.append(d)
            for lnk in grp.iter(MSBUILD_NS + "Link"):
                for e in lnk.iter(MSBUILD_NS + "AdditionalDependencies"):
                    if _cond_ok(e, config):
                        for dep in (e.text or "").split(";"):
                            dep = dep.strip()
                            if dep.lower().endswith(".lib"):
                                stem = dep[:-4].lower()
                                target = name_by_lower.get(stem)
                                if target and target != name:
                                    link_deps_set.add(target)

        if os.path.isdir(zlib_vendor) and zlib_vendor not in incs:
            incs.append(zlib_vendor)

        proj_refs: list[str] = []
        for item in tree.iter(MSBUILD_NS + "ProjectReference"):
            inc = item.get("Include")
            if inc:
                stem = Path(inc).stem.lower()
                target = name_by_lower.get(stem)
                if target and target != name and target not in proj_refs:
                    proj_refs.append(target)

        tus: list[TranslationUnitSpec] = []
        for item in tree.iter(MSBUILD_NS + "ClCompile"):
            inc = item.get("Include")
            if not inc:
                continue
            excluded = False
            for ex in item.iter(MSBUILD_NS + "ExcludedFromBuild"):
                if _cond_ok(ex, config) and (ex.text or "").strip().lower() == "true":
                    excluded = True
                    break
            if excluded:
                continue
            tu_abs = os.path.normpath(os.path.join(base, inc))
            if not os.path.exists(tu_abs):
                continue
            tu_rel = to_posix_rel(tu_abs, repo_root)
            extra_incs: list[str] = []
            extra_defs: list[str] = []
            for e in item.iter(MSBUILD_NS + "AdditionalIncludeDirectories"):
                if _cond_ok(e, config):
                    extra_incs.extend(_expand_dirs(e.text, base))
            for e in item.iter(MSBUILD_NS + "PreprocessorDefinitions"):
                if _cond_ok(e, config):
                    for d in (e.text or "").split(";"):
                        d = d.strip()
                        if d and not d.startswith("%("):
                            extra_defs.append(d)
            tu_defs = defines + [d for d in extra_defs if d not in defines]
            tu_incs = extra_incs + [i for i in incs if i not in extra_incs]
            tus.append(
                TranslationUnitSpec(
                    module=name,
                    path=tu_rel,
                    abs_path=tu_abs,
                    defines=tu_defs,
                    include_dirs=tu_incs,
                    is_third_party=is_third_party_path(tu_rel) or bool(mod_meta.get(name, {}).get("isThirdParty")),
                )
            )

        declared_headers: list[str] = []
        for item in tree.iter(MSBUILD_NS + "ClInclude"):
            inc = item.get("Include")
            if not inc:
                continue
            h_abs = os.path.normpath(os.path.join(base, inc))
            if os.path.exists(h_abs):
                declared_headers.append(to_posix_rel(h_abs, repo_root))

        meta = mod_meta.get(name, {})
        modules[name] = ModuleSpec(
            name=name,
            guid=guid,
            kind=kind,
            project_file=to_posix_rel(vcx_abs, repo_root),
            source_dir=to_posix_rel(vcx_abs.parent, repo_root),
            group=meta.get("group", "engine_core"),
            summary=meta.get("summary", ""),
            is_third_party=bool(meta.get("isThirdParty", False)),
            is_resource=bool(meta.get("isResource", False)),
            project_refs=sorted(proj_refs),
            link_deps=sorted(link_deps_set),
            runtime_deps=[],
            tus=tus,
            declared_headers=declared_headers,
        )

    for src_mod, dst_mod in RUNTIME_LOAD_EDGES:
        if src_mod in modules and dst_mod in modules:
            if dst_mod not in modules[src_mod].runtime_deps:
                modules[src_mod].runtime_deps.append(dst_mod)
    for m in modules.values():
        m.runtime_deps.sort()

    # Build file ownership map across src/
    # Priority:
    # 1. src/include/<Folder>/... -> INCLUDE_FOLDER_TO_MODULE
    # 2. Longest matching module source_dir prefix
    # 3. Direct TU or ClInclude ownership (e.g. RemoteCommon -> RemoteClient, IVP -> Common)
    source_dir_pairs = sorted(
        [(m.source_dir.lower() + "/", m.name, m.source_dir) for m in modules.values()],
        key=lambda x: -len(x[0]),
    )
    tu_owner_map: dict[str, list[str]] = {}
    header_owner_map: dict[str, list[str]] = {}
    for m in modules.values():
        for tu in m.tus:
            tu_owner_map.setdefault(tu.path.lower(), []).append(m.name)
        for h in m.declared_headers:
            header_owner_map.setdefault(h.lower(), []).append(m.name)

    files: dict[str, FileRecord] = {}
    src_root = repo_root / "src"
    for dirpath, dirnames, filenames in os.walk(str(src_root)):
        dirnames[:] = [d for d in dirnames if d not in EXCLUDED_DIRS]
        for fname in filenames:
            ext = os.path.splitext(fname)[1].lower()
            if ext not in SOURCE_EXTS:
                continue
            abs_p = os.path.join(dirpath, fname)
            rel_p = to_posix_rel(abs_p, repo_root)
            rel_low = rel_p.lower()

            owner = ""
            subsystem = ""

            # 1. Shared headers under src/include/
            if rel_low.startswith("src/include/"):
                rest = rel_p[len("src/include/"):]
                parts = rest.split("/")
                if len(parts) >= 2:
                    folder = parts[0]
                    owner = INCLUDE_FOLDER_TO_MODULE.get(folder.lower(), "")
                    if not owner and rel_low in header_owner_map:
                        owner = header_owner_map[rel_low][0]
                    if not owner:
                        owner = "Common"
                    sub_parts = parts[1:-1]
                    subsystem = "include/" + folder + (("/" + "/".join(sub_parts)) if sub_parts else "")
                else:
                    owner = "Common"
                    subsystem = "include"
            else:
                # 2. Module source_dir prefix
                for prefix, mname, orig_dir in source_dir_pairs:
                    if rel_low.startswith(prefix):
                        owner = mname
                        rest = rel_p[len(orig_dir) + 1:]
                        sub_dir = os.path.dirname(rest).replace("\\", "/")
                        subsystem = sub_dir
                        break

                # 3. Fallback: RemoteCommon / IVP / declared in vcxproj
                if not owner:
                    if rel_low in tu_owner_map:
                        owner = tu_owner_map[rel_low][0]
                    elif rel_low in header_owner_map:
                        owner = header_owner_map[rel_low][0]
                    elif rel_low.startswith("src/network/remotecommon/"):
                        owner = "RemoteClient"
                    elif rel_low.startswith("src/thirdparty/ivp/"):
                        owner = "Common"
                    else:
                        owner = "Common"
                    # Subsystem from relative path under src/
                    if rel_low.startswith("src/thirdparty/ivp/"):
                        rest = rel_p[len("src/ThirdParty/"):]
                        subsystem = os.path.dirname(rest).replace("\\", "/")
                    elif rel_low.startswith("src/network/remotecommon/"):
                        rest = rel_p[len("src/Network/"):]
                        subsystem = os.path.dirname(rest).replace("\\", "/")
                    else:
                        subsystem = os.path.dirname(rel_p[len("src/"):]).replace("\\", "/")

            try:
                raw = open(abs_p, "rb").read()
                line_count = raw.count(b"\n") + (1 if raw else 0)
                size_bytes = len(raw)
            except OSError:
                line_count = 0
                size_bytes = 0

            third_party = is_third_party_path(rel_p) or modules[owner].is_third_party
            files[rel_p] = FileRecord(
                path=rel_p,
                module=owner,
                subsystem=subsystem,
                lines=line_count,
                size_bytes=size_bytes,
                is_header=ext in {".h", ".hpp", ".inl", ".inc"},
                is_third_party=third_party,
                tu_modules=sorted(set(tu_owner_map.get(rel_low, []))),
            )

    return modules, files


def build_subsystem_tree(module_files: list[FileRecord]) -> list[dict]:
    """Build a nested subsystem tree for a module's files."""
    nodes: dict[str, dict] = {}

    def ensure_node(sub_path: str) -> dict:
        if sub_path in nodes:
            return nodes[sub_path]
        name = sub_path.split("/")[-1] if sub_path else "(root)"
        parent = "/".join(sub_path.split("/")[:-1]) if "/" in sub_path else ("" if sub_path else None)
        node = {
            "path": sub_path,
            "name": name,
            "parent": parent,
            "fileCount": 0,
            "lineCount": 0,
            "directFiles": [],
            "children": [],
        }
        nodes[sub_path] = node
        if parent is not None:
            pnode = ensure_node(parent)
            if sub_path not in pnode["children"]:
                pnode["children"].append(sub_path)
        return node

    for fr in sorted(module_files, key=lambda x: x.path.lower()):
        node = ensure_node(fr.subsystem)
        node["directFiles"].append(fr.path)
        # Bubble counts up to root
        cur: str | None = fr.subsystem
        while cur is not None:
            n = nodes[cur]
            n["fileCount"] += 1
            n["lineCount"] += fr.lines
            cur = n["parent"]

    for n in nodes.values():
        n["children"].sort(key=str.lower)

    return sorted(nodes.values(), key=lambda x: (x["path"].count("/"), x["path"].lower()))
