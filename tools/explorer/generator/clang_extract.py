"""libclang-based C++ extractor with per-TU content-hash caching.

Uses libclang via ctypes (no external Python packages required). Parses Release|Win32
translation units using flags from src/Freelancer.sln and each .vcxproj, and caches
each TU's extracted AST facts keyed by content hashes of the TU, its included headers,
and compiler arguments.
"""

from __future__ import annotations

import ctypes
import glob
import gzip
import hashlib
import json
import multiprocessing
import os
import subprocess
import sys
import time
from ctypes import CFUNCTYPE, POINTER, Structure, c_char_p, c_int, c_longlong, c_uint, c_void_p
from pathlib import Path

from .projects import ModuleSpec, TranslationUnitSpec, to_posix_rel

CACHE_FORMAT_VERSION = 2

# libclang cursor kinds we record as declarations
DECL_KINDS = {
    2: "struct",
    3: "union",
    4: "class",
    5: "enum",
    6: "field",
    7: "enumerator",
    8: "function",
    9: "var",
    20: "typedef",
    21: "method",
    22: "namespace",
    24: "ctor",
    25: "dtor",
    26: "conversion",
    30: "function_template",
    31: "class_template",
    32: "class_template_partial",
    36: "type_alias",
}

ACCESS_MAP = {
    0: "none",
    1: "public",
    2: "protected",
    3: "private",
}


class CXString(Structure):
    _fields_ = [("data", c_void_p), ("flags", c_uint)]


class CXCursor(Structure):
    _fields_ = [("kind", c_int), ("xdata", c_int), ("data", c_void_p * 3)]


class CXSourceLocation(Structure):
    _fields_ = [("ptr_data", c_void_p * 2), ("int_data", c_uint)]


class CXSourceRange(Structure):
    _fields_ = [("ptr_data", c_void_p * 2), ("begin_int_data", c_uint), ("end_int_data", c_uint)]


class CXType(Structure):
    _fields_ = [("kind", c_int), ("data", c_void_p * 2)]


VISITOR = CFUNCTYPE(c_int, CXCursor, CXCursor, c_void_p)
INCVISITOR = CFUNCTYPE(None, c_void_p, POINTER(CXSourceLocation), c_uint, c_void_p)


def find_libclang_path() -> str:
    """Locate libclang.dll (or libclang.so/.dylib) on the current machine."""
    env_path = os.environ.get("LIBCLANG_PATH")
    if env_path:
        p = Path(env_path)
        if p.is_file():
            return str(p)
        if p.is_dir():
            for cand in ("libclang.dll", "libclang.so", "libclang.dylib"):
                if (p / cand).is_file():
                    return str(p / cand)

    # Check Visual Studio installations via vswhere
    vswhere = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
    if vswhere.is_file():
        try:
            out = subprocess.check_output(
                [str(vswhere), "-all", "-property", "installationPath"],
                text=True,
                stderr=subprocess.DEVNULL,
                timeout=10,
            )
            for line in reversed(out.splitlines()):
                inst = Path(line.strip())
                for rel in (
                    r"VC\Tools\Llvm\x64\bin\libclang.dll",
                    r"VC\Tools\Llvm\bin\libclang.dll",
                ):
                    cand = inst / rel
                    if cand.is_file():
                        return str(cand)
        except Exception:
            pass

    # Standard fallback paths
    candidates = [
        r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\libclang.dll",
        r"C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\Llvm\x64\bin\libclang.dll",
        r"C:\Program Files\Microsoft Visual Studio\18\Professional\VC\Tools\Llvm\x64\bin\libclang.dll",
        r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\libclang.dll",
        r"C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Tools\Llvm\x64\bin\libclang.dll",
        r"C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\libclang.dll",
        r"C:\Program Files\LLVM\bin\libclang.dll",
    ]
    for cand in candidates:
        if os.path.isfile(cand):
            return cand

    # Check if Python 'libclang' package is installed
    try:
        import clang.cindex  # type: ignore

        pkg_dir = Path(clang.cindex.__file__).resolve().parent / "native"
        for name in ("libclang.dll", "libclang.so", "libclang.dylib"):
            if (pkg_dir / name).is_file():
                return str(pkg_dir / name)
    except Exception:
        pass

    raise FileNotFoundError(
        "Could not locate libclang.dll. Install Visual Studio's C++ Clang tools, LLVM, "
        "or set LIBCLANG_PATH to the directory containing libclang.dll."
    )


def find_system_include_dirs(dll_path: str) -> list[str]:
    """Locate Clang builtin, MSVC STL/ATL/MFC, and Windows 10/11 SDK include directories.

    Passing these explicitly via -isystem avoids relying on Windows registry / COM lookup
    inside libclang and makes builds reproducible across local machines and CI runners.
    """
    dirs: list[str] = []

    def add_if_dir(p: str):
        if p and os.path.isdir(p) and p not in dirs:
            dirs.append(p)

    # 1. Clang builtin headers relative to libclang.dll
    dll_parent = Path(dll_path).resolve().parent.parent
    clang_inc = sorted(glob.glob(str(dll_parent / "lib" / "clang" / "*" / "include")))
    if clang_inc:
        add_if_dir(clang_inc[-1])

    # 2. Check environment variables (e.g. from Developer Command Prompt / CI setup-msvc)
    env_inc = os.environ.get("INCLUDE", "")
    if env_inc:
        for part in env_inc.split(os.pathsep):
            add_if_dir(part.strip())

    # 3. Visual Studio MSVC + ATL/MFC include directories (prefer newest installed)
    msvc_patterns = [
        r"C:\Program Files\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\include",
        r"C:\Program Files (x86)\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\include",
    ]
    msvc_hits: list[str] = []
    for pat in msvc_patterns:
        msvc_hits.extend(glob.glob(pat))
    # Sort descending by VS year and MSVC version
    msvc_hits.sort(reverse=True)
    if msvc_hits:
        best_inc = msvc_hits[0]
        add_if_dir(best_inc)
        atlmfc = os.path.join(os.path.dirname(best_inc), "atlmfc", "include")
        add_if_dir(atlmfc)

    # 4. Windows 10 / 11 SDK include directories (ucrt, shared, um, winrt)
    sdk_roots = sorted(glob.glob(r"C:\Program Files (x86)\Windows Kits\10\Include\10.*"))
    if sdk_roots:
        best_sdk = sdk_roots[-1]
        for sub in ("ucrt", "shared", "um", "winrt"):
            add_if_dir(os.path.join(best_sdk, sub))

    return dirs


_lib = None
_lib_path: str | None = None


def _load_libclang(dll_path: str | None = None):
    global _lib, _lib_path
    if _lib is not None:
        return _lib
    path = dll_path or find_libclang_path()
    _lib_path = path
    dll_dir = os.path.dirname(path)
    if hasattr(os, "add_dll_directory") and dll_dir:
        os.add_dll_directory(dll_dir)
    lib = ctypes.CDLL(path)

    sigs = [
        ("clang_createIndex", c_void_p, [c_int, c_int]),
        ("clang_disposeIndex", None, [c_void_p]),
        ("clang_parseTranslationUnit", c_void_p, [c_void_p, c_char_p, POINTER(c_char_p), c_int, c_void_p, c_uint, c_uint]),
        ("clang_disposeTranslationUnit", None, [c_void_p]),
        ("clang_getTranslationUnitCursor", CXCursor, [c_void_p]),
        ("clang_visitChildren", c_uint, [CXCursor, VISITOR, c_void_p]),
        ("clang_getCursorKind", c_int, [CXCursor]),
        ("clang_getCursorSpelling", CXString, [CXCursor]),
        ("clang_getCursorDisplayName", CXString, [CXCursor]),
        ("clang_getCursorUSR", CXString, [CXCursor]),
        ("clang_getCString", c_char_p, [CXString]),
        ("clang_disposeString", None, [CXString]),
        ("clang_getCursorLocation", CXSourceLocation, [CXCursor]),
        ("clang_getSpellingLocation", None, [CXSourceLocation, POINTER(c_void_p), POINTER(c_uint), POINTER(c_uint), POINTER(c_uint)]),
        ("clang_getExpansionLocation", None, [CXSourceLocation, POINTER(c_void_p), POINTER(c_uint), POINTER(c_uint), POINTER(c_uint)]),
        ("clang_getFileName", CXString, [c_void_p]),
        ("clang_getCursorReferenced", CXCursor, [CXCursor]),
        ("clang_getCursorSemanticParent", CXCursor, [CXCursor]),
        ("clang_Cursor_isNull", c_int, [CXCursor]),
        ("clang_isCursorDefinition", c_uint, [CXCursor]),
        ("clang_CXXMethod_isVirtual", c_uint, [CXCursor]),
        ("clang_CXXMethod_isPureVirtual", c_uint, [CXCursor]),
        ("clang_CXXMethod_isStatic", c_uint, [CXCursor]),
        ("clang_CXXMethod_isConst", c_uint, [CXCursor]),
        ("clang_getCursorType", CXType, [CXCursor]),
        ("clang_getCursorResultType", CXType, [CXCursor]),
        ("clang_getTypeSpelling", CXString, [CXType]),
        ("clang_isReference", c_uint, [c_int]),
        ("clang_isExpression", c_uint, [c_int]),
        ("clang_Cursor_getStorageClass", c_int, [CXCursor]),
        ("clang_getCursorLinkage", c_int, [CXCursor]),
        ("clang_getNumOverloadedDecls", c_uint, [CXCursor]),
        ("clang_getOverloadedDecl", CXCursor, [CXCursor, c_uint]),
        ("clang_getCursorExtent", CXSourceRange, [CXCursor]),
        ("clang_getRangeStart", CXSourceLocation, [CXSourceRange]),
        ("clang_getRangeEnd", CXSourceLocation, [CXSourceRange]),
        ("clang_getInclusions", None, [c_void_p, INCVISITOR, c_void_p]),
        ("clang_getNumDiagnostics", c_uint, [c_void_p]),
        ("clang_getDiagnostic", c_void_p, [c_void_p, c_uint]),
        ("clang_getDiagnosticSeverity", c_int, [c_void_p]),
        ("clang_formatDiagnostic", CXString, [c_void_p, c_uint]),
        ("clang_disposeDiagnostic", None, [c_void_p]),
        ("clang_getOverriddenCursors", None, [CXCursor, POINTER(POINTER(CXCursor)), POINTER(c_uint)]),
        ("clang_disposeOverriddenCursors", None, [POINTER(CXCursor)]),
        ("clang_Cursor_getOffsetOfField", c_longlong, [CXCursor]),
        ("clang_Type_getSizeOf", c_longlong, [CXType]),
        ("clang_getCXXAccessSpecifier", c_int, [CXCursor]),
        ("clang_getEnumConstantDeclValue", c_longlong, [CXCursor]),
    ]
    for name, res, args in sigs:
        fn = getattr(lib, name)
        fn.restype = res
        fn.argtypes = args
    _lib = lib
    return lib


def _cxstr(lib, cx: CXString) -> str:
    val = lib.clang_getCString(cx)
    lib.clang_disposeString(cx)
    return val.decode("utf-8", "replace") if val else ""


def _file_sha256(abs_path: str, hash_cache: dict[str, str]) -> str:
    h = hash_cache.get(abs_path)
    if h is not None:
        return h
    try:
        data = open(abs_path, "rb").read()
        h = hashlib.sha256(data).hexdigest()
    except OSError:
        h = "MISSING"
    hash_cache[abs_path] = h
    return h


def _args_fingerprint(module: str, tu_rel: str, defines: list[str], include_dirs: list[str], repo_root: str) -> str:
    rel_incs = []
    root_p = Path(repo_root)
    for d in include_dirs:
        try:
            rel_incs.append(os.path.relpath(d, str(root_p)).replace("\\", "/").lower())
        except ValueError:
            rel_incs.append(d.replace("\\", "/").lower())
    payload = json.dumps(
        {
            "v": CACHE_FORMAT_VERSION,
            "m": module,
            "tu": tu_rel.lower(),
            "d": defines,
            "i": rel_incs,
        },
        separators=(",", ":"),
    ).encode("utf-8")
    return hashlib.sha256(payload).hexdigest()


def _cache_file_path(cache_dir: Path, module: str, tu_rel: str) -> Path:
    key = hashlib.sha1(f"{module}:{tu_rel.lower()}".encode("utf-8")).hexdigest()[:16]
    safe_stem = Path(tu_rel).stem[:40]
    return cache_dir / f"{module}_{safe_stem}_{key}.json.gz"


def _load_valid_cache(
    cache_path: Path,
    expected_args_fp: str,
    repo_root: str,
    hash_cache: dict[str, str],
) -> dict | None:
    if not cache_path.is_file():
        return None
    try:
        with gzip.open(cache_path, "rt", encoding="utf-8") as fh:
            data = json.load(fh)
    except Exception:
        return None
    if data.get("cacheVersion") != CACHE_FORMAT_VERSION:
        return None
    if data.get("argsFingerprint") != expected_args_fp:
        return None
    file_hashes: dict[str, str] = data.get("fileHashes", {})
    if not file_hashes:
        return None
    for rel_p, old_hash in file_hashes.items():
        abs_p = os.path.join(repo_root, rel_p.replace("/", os.sep))
        if _file_sha256(abs_p, hash_cache) != old_hash:
            return None
    return data


def _worker_init(dll_path: str):
    _load_libclang(dll_path)


def _parse_single_tu(job: tuple) -> dict:
    repo_root, cache_dir_str, module, tu_rel, tu_abs, defines, include_dirs, sys_include_dirs, args_fp = job
    lib = _load_libclang()
    t0 = time.time()

    src_norm = os.path.normcase(os.path.join(repo_root, "src"))
    obj_norm = os.path.normcase(os.path.join(src_norm, "obj")) + os.sep
    fname_cache: dict[int, str] = {}
    norm_cache: dict[str, str] = {}
    rel_cache: dict[str, str] = {}

    def get_fname(fptr) -> str | None:
        if not fptr:
            return None
        v = fname_cache.get(fptr)
        if v is None:
            v = fname_cache[fptr] = _cxstr(lib, lib.clang_getFileName(fptr))
        return v

    def norm_p(p: str | None) -> str:
        if not p:
            return ""
        v = norm_cache.get(p)
        if v is None:
            v = norm_cache[p] = os.path.normcase(os.path.normpath(p))
        return v

    def under_src(p: str | None) -> bool:
        if not p:
            return False
        np = norm_p(p)
        return np.startswith(src_norm + os.sep) and not np.startswith(obj_norm)

    def rel_p(p: str | None) -> str:
        if not p:
            return ""
        v = rel_cache.get(p)
        if v is None:
            v = rel_cache[p] = to_posix_rel(p, Path(repo_root))
        return v

    def loc_of(sl: CXSourceLocation, expansion: bool = False):
        f = c_void_p()
        line = c_uint()
        col = c_uint()
        off = c_uint()
        fn = lib.clang_getExpansionLocation if expansion else lib.clang_getSpellingLocation
        fn(sl, ctypes.byref(f), ctypes.byref(line), ctypes.byref(col), ctypes.byref(off))
        if not f.value:
            return None, 0, 0
        return get_fname(f.value), line.value, col.value

    def cursor_loc(c: CXCursor, expansion: bool = False):
        return loc_of(lib.clang_getCursorLocation(c), expansion)

    args = [
        "--target=i686-pc-windows-msvc",
        "-fms-compatibility",
        "-fms-extensions",
        "-fms-compatibility-version=19.44",
        "-std=c++17",
        "-fsyntax-only",
        "-Wno-everything",
        "-ferror-limit=0",
        "-D_MSC_VER=1944",
        "-D_MSC_FULL_VER=194400000",
        "-fno-delayed-template-parsing",
    ]
    args += ["-I" + i for i in include_dirs]
    for si in sys_include_dirs:
        args.extend(["-isystem", si])
    args += ["-D" + d for d in defines]
    if tu_abs.lower().endswith(".c"):
        args = [a for a in args if not a.startswith("-std=c++") and a != "-fno-delayed-template-parsing"] + ["-xc"]

    argv = (c_char_p * len(args))(*[a.encode("utf-8") for a in args])
    index = lib.clang_createIndex(0, 0)
    # 0x200 = CXTranslationUnit_KeepGoing
    tu = lib.clang_parseTranslationUnit(index, tu_abs.encode("utf-8"), argv, len(args), None, 0, 0x200)

    res = {
        "cacheVersion": CACHE_FORMAT_VERSION,
        "argsFingerprint": args_fp,
        "tu": tu_rel,
        "module": module,
        "error": None,
        "errors": 0,
        "errorMsgs": [],
        "includes": [],
        "directIncludes": [],
        "decls": [],
        "usrsig": [],
        "refs": [],
        "usrinfo": [],
        "bases": [],
        "seconds": 0.0,
        "fileHashes": {},
    }

    if not tu:
        res["error"] = "clang_parseTranslationUnit returned null"
        lib.clang_disposeIndex(index)
        return res

    # Diagnostics
    nd = lib.clang_getNumDiagnostics(tu)
    for i in range(nd):
        dg = lib.clang_getDiagnostic(tu, i)
        if lib.clang_getDiagnosticSeverity(dg) >= 3:
            res["errors"] += 1
            if len(res["errorMsgs"]) < 6:
                msg = _cxstr(lib, lib.clang_formatDiagnostic(dg, 0x1 | 0x2)).replace(repo_root, "").replace("\\", "/")
                res["errorMsgs"].append(msg)
        lib.clang_disposeDiagnostic(dg)

    # Included src/ files + direct include graph edges
    incl_set: set[str] = set()
    direct_inc_edges: set[tuple[str, str]] = set()

    def inc_cb(fptr, stack, stack_len, data):
        p = get_fname(fptr)
        if not under_src(p):
            return
        rp = rel_p(p)
        incl_set.add(rp)
        if stack_len > 0:
            includer_f, _, _ = loc_of(stack[0])
            if under_src(includer_f):
                direct_inc_edges.add((rel_p(includer_f), rp))

    icb = INCVISITOR(inc_cb)
    lib.clang_getInclusions(tu, icb, None)
    res["includes"] = sorted(incl_set)
    res["directIncludes"] = [list(e) for e in sorted(direct_inc_edges)]

    seen_decl: set[tuple[str, str, bool]] = set()
    seen_ref: set[tuple[str, str]] = set()
    seen_usrinfo: set[str] = set()
    seen_bases: set[tuple] = set()
    tu_sites: dict[str, set[str]] = {}
    tu_refs: dict[str, list[str]] = {}
    decls_out = res["decls"]

    def add_ref(r: CXCursor, where: str):
        rk = lib.clang_getCursorKind(r)
        if rk == 49:  # overloaded decl ref
            for i in range(lib.clang_getNumOverloadedDecls(r)):
                add_ref(lib.clang_getOverloadedDecl(r, i), where)
            return
        if rk not in DECL_KINDS:
            return
        rp, rl, rc = cursor_loc(r)
        if not under_src(rp):
            return
        usr = _cxstr(lib, lib.clang_getCursorUSR(r))
        if not usr:
            return
        tu_sites.setdefault(usr, set())
        key = (usr, where)
        if key in seen_ref:
            return
        seen_ref.add(key)
        tu_refs.setdefault(usr, []).append(where)
        if usr not in seen_usrinfo:
            seen_usrinfo.add(usr)
            res["usrinfo"].append([usr, f"{rel_p(rp)}:{rl}:{rc}", _cxstr(lib, lib.clang_getCursorSpelling(r))])

    def record_decl(c: CXCursor, k: int, path: str, line: int, col: int):
        name = _cxstr(lib, lib.clang_getCursorSpelling(c))
        if not name:
            return
        usr = _cxstr(lib, lib.clang_getCursorUSR(c))
        whc = f"{rel_p(path)}:{line}:{col}"
        key = usr or f"{name}@{whc}"
        tu_sites.setdefault(key, set()).add(whc)
        definition = bool(lib.clang_isCursorDefinition(c))
        dk = (key, whc, definition)
        if dk in seen_decl:
            return
        seen_decl.add(dk)

        parent = lib.clang_getCursorSemanticParent(c)
        isnull = bool(lib.clang_Cursor_isNull(parent))
        pk = lib.clang_getCursorKind(parent) if not isnull else 0
        pname = _cxstr(lib, lib.clang_getCursorSpelling(parent)) if not isnull else ""
        pusr = _cxstr(lib, lib.clang_getCursorUSR(parent)) if not isnull else ""
        ppath, pl, pc = cursor_loc(parent) if not isnull else (None, 0, 0)
        ploc = f"{rel_p(ppath)}:{pl}:{pc}" if ppath and under_src(ppath) else ""

        # Skip function-local variables (semantic parent is a function/method/ctor/dtor)
        if k == 9 and pk in (8, 21, 24, 25, 26, 30):
            return

        d: dict = {
            "key": key,
            "name": name,
            "kind": DECL_KINDS[k],
            "where": whc,
            "definition": definition,
            "parent": pname,
            "parentKind": DECL_KINDS.get(pk, ""),
            "parentUsr": pusr,
            "parentLoc": ploc,
        }

        if k in (6, 9, 21, 24, 25, 26, 30):
            acc = lib.clang_getCXXAccessSpecifier(c)
            if acc in ACCESS_MAP and acc != 0:
                d["access"] = ACCESS_MAP[acc]

        if k in (8, 21, 24, 25, 26, 30):
            d["displayName"] = _cxstr(lib, lib.clang_getCursorDisplayName(c))
            res_ty = _cxstr(lib, lib.clang_getTypeSpelling(lib.clang_getCursorResultType(c)))
            if res_ty and k not in (24, 25):
                d["returnType"] = res_ty

        if k in (6, 9, 20, 36):
            d["type"] = _cxstr(lib, lib.clang_getTypeSpelling(lib.clang_getCursorType(c)))

        if k in (21, 25):
            if lib.clang_CXXMethod_isVirtual(c):
                d["virtual"] = True
                if lib.clang_CXXMethod_isPureVirtual(c):
                    d["pureVirtual"] = True
                arr = POINTER(CXCursor)()
                n = c_uint()
                lib.clang_getOverriddenCursors(c, ctypes.byref(arr), ctypes.byref(n))
                if n.value:
                    ovs = []
                    for i in range(n.value):
                        oc = arr[i]
                        op, _, _ = cursor_loc(oc)
                        oc_par = lib.clang_getCursorSemanticParent(oc)
                        ovs.append([
                            _cxstr(lib, lib.clang_getCursorUSR(oc)),
                            _cxstr(lib, lib.clang_getCursorSpelling(oc_par)),
                            not under_src(op),
                        ])
                    d["overrides"] = ovs
                if arr:
                    lib.clang_disposeOverriddenCursors(arr)
            if lib.clang_CXXMethod_isStatic(c):
                d["static"] = True
            if lib.clang_CXXMethod_isConst(c):
                d["const"] = True

        if k == 6:
            off = lib.clang_Cursor_getOffsetOfField(c)
            if off >= 0:
                d["offset"] = off // 8

        if k == 7:
            d["enumValue"] = lib.clang_getEnumConstantDeclValue(c)

        if k in (2, 3, 4) and definition:
            sz = lib.clang_Type_getSizeOf(lib.clang_getCursorType(c))
            if sz >= 0:
                d["size"] = sz

        if k in (2, 3, 4, 5, 8, 21, 24, 25, 26, 30, 31) and definition:
            ext = lib.clang_getCursorExtent(c)
            p0, l0, _ = loc_of(lib.clang_getRangeStart(ext))
            p1, l1, _ = loc_of(lib.clang_getRangeEnd(ext))
            if p0 and p1 and norm_p(p0) == norm_p(p1):
                d["body"] = [l0, l1]

        if k == 9:
            d["storage"] = lib.clang_Cursor_getStorageClass(c)
            d["linkage"] = lib.clang_getCursorLinkage(c)

        decls_out.append(d)

    def visit(c: CXCursor, parent: CXCursor, data):
        k = lib.clang_getCursorKind(c)
        if k in (500, 501, 502, 503):
            return 1
        epath, _, _ = cursor_loc(c, expansion=True)
        if epath is None:
            return 2
        if not under_src(epath):
            return 1
        path, line, col = cursor_loc(c)
        if k in DECL_KINDS and under_src(path):
            record_decl(c, k, path, line, col)
        elif k == 44 and under_src(path):
            b = lib.clang_getCursorReferenced(c)
            if not lib.clang_Cursor_isNull(b):
                bp, _, _ = cursor_loc(b)
                rp_, rl_, rc_ = cursor_loc(parent)
                if rp_ and under_src(rp_):
                    acc = ACCESS_MAP.get(lib.clang_getCXXAccessSpecifier(c), "public")
                    item = (
                        _cxstr(lib, lib.clang_getCursorUSR(parent)),
                        f"{rel_p(rp_)}:{rl_}:{rc_}",
                        _cxstr(lib, lib.clang_getCursorUSR(b)),
                        _cxstr(lib, lib.clang_getCursorSpelling(b)),
                        not under_src(bp),
                        acc,
                    )
                    if item not in seen_bases:
                        seen_bases.add(item)
                        res["bases"].append(list(item))

        if k != 103 and (lib.clang_isReference(k) or lib.clang_isExpression(k)) and under_src(path):
            r = lib.clang_getCursorReferenced(c)
            if not lib.clang_Cursor_isNull(r):
                add_ref(r, f"{rel_p(path)}:{line}:{col}")
        return 2

    cb = VISITOR(visit)
    lib.clang_visitChildren(lib.clang_getTranslationUnitCursor(tu), cb, None)
    lib.clang_disposeTranslationUnit(tu)
    lib.clang_disposeIndex(index)

    for usr, sites in tu_sites.items():
        sig = sorted(sites)
        res["usrsig"].append([usr, sig])
        if usr in tu_refs:
            res["refs"].append([usr, sig, tu_refs[usr]])

    # Record content hashes of the TU and all included src/ files for future cache hits
    file_hashes: dict[str, str] = {}
    local_hcache: dict[str, str] = {}
    file_hashes[tu_rel] = _file_sha256(tu_abs, local_hcache)
    for inc_rel in res["includes"]:
        inc_abs = os.path.join(repo_root, inc_rel.replace("/", os.sep))
        file_hashes[inc_rel] = _file_sha256(inc_abs, local_hcache)
    res["fileHashes"] = file_hashes
    res["seconds"] = round(time.time() - t0, 2)

    # Write cache file atomically
    cache_path = _cache_file_path(Path(cache_dir_str), module, tu_rel)
    tmp_path = cache_path.with_suffix(".tmp")
    try:
        with gzip.open(tmp_path, "wt", encoding="utf-8", compresslevel=4) as fh:
            json.dump(res, fh, separators=(",", ":"))
        os.replace(tmp_path, cache_path)
    except OSError:
        pass

    return res


def extract_all_tus(
    repo_root: Path,
    modules: dict[str, ModuleSpec],
    cache_dir: Path,
    jobs: int | None = None,
    only_modules: set[str] | None = None,
    skip_third_party: bool = True,
    verbose: bool = True,
) -> tuple[list[dict], dict]:
    """Parse (or load from content-hash cache) all TUs across the solution."""
    cache_dir.mkdir(parents=True, exist_ok=True)
    dll_path = find_libclang_path()
    sys_include_dirs = find_system_include_dirs(dll_path)
    repo_root_str = str(repo_root.resolve())

    all_specs: list[TranslationUnitSpec] = []
    for mod_name, mod in sorted(modules.items()):
        if only_modules and mod_name not in only_modules:
            continue
        if skip_third_party and mod.is_third_party:
            continue
        for tu in mod.tus:
            if skip_third_party and tu.is_third_party:
                continue
            all_specs.append(tu)

    # Check cache first
    t0 = time.time()
    hash_cache: dict[str, str] = {}
    results: list[dict] = []
    to_parse: list[tuple] = []
    cache_hits = 0

    for spec in all_specs:
        args_fp = _args_fingerprint(spec.module, spec.path, spec.defines, spec.include_dirs, repo_root_str)
        cpath = _cache_file_path(cache_dir, spec.module, spec.path)
        cached = _load_valid_cache(cpath, args_fp, repo_root_str, hash_cache)
        if cached is not None:
            results.append(cached)
            cache_hits += 1
        else:
            to_parse.append((
                repo_root_str,
                str(cache_dir),
                spec.module,
                spec.path,
                spec.abs_path,
                spec.defines,
                spec.include_dirs,
                sys_include_dirs,
                args_fp,
            ))

    # Heaviest modules first for better multicore load balancing
    heavy = {"freelancer", "Common", "Server", "Content"}
    to_parse.sort(key=lambda j: (j[2] not in heavy, j[2], j[3]))

    if verbose:
        print(
            f"[clang] total TUs={len(all_specs)} cache_hits={cache_hits} to_parse={len(to_parse)} "
            f"(libclang={dll_path})",
            flush=True,
        )

    t_parse = time.time()
    if to_parse:
        n_workers = jobs or max(1, min(len(to_parse), (os.cpu_count() or 4) - 2))
        done = 0
        with multiprocessing.Pool(n_workers, initializer=_worker_init, initargs=(dll_path,)) as pool:
            for r in pool.imap_unordered(_parse_single_tu, to_parse, chunksize=1):
                done += 1
                results.append(r)
                if verbose and (done % 50 == 0 or done == len(to_parse) or r["error"] or r["errors"]):
                    print(
                        f"  [{done:4d}/{len(to_parse)}] {r['module']:14s} {r['tu']:55s} "
                        f"{r['seconds']:5.2f}s errs={r['errors']}",
                        flush=True,
                    )

    total_sec = round(time.time() - t0, 2)
    parse_sec = round(time.time() - t_parse, 2)
    err_tus = [r for r in results if r["error"] or r["errors"]]
    stats = {
        "totalTus": len(all_specs),
        "cacheHits": cache_hits,
        "parsedCount": len(to_parse),
        "errorTuCount": len(err_tus),
        "totalErrorDiagnostics": sum(r["errors"] for r in results),
        "totalSeconds": total_sec,
        "parseSeconds": parse_sec,
        "libclang": dll_path,
    }
    if verbose:
        print(
            f"[clang] finished in {total_sec}s (parse={parse_sec}s), "
            f"TUs with errors={stats['errorTuCount']} (diagnostics={stats['totalErrorDiagnostics']})",
            flush=True,
        )
    return results, stats
