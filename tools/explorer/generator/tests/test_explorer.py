"""Unit tests for the Freelancer Code Explorer generator, anchor resolver, retail lookup, and INI extractor."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.ini_extract import build_ini_index, extract_ini_keys_from_text
from tools.explorer.generator.model_builder import (
    _sanitize_type_spelling,
    assemble_model,
    extract_file_header_doc,
    extract_symbol_doc_comment,
    write_model_shards,
)
from tools.explorer.generator.projects import FileRecord, ModuleSpec, TranslationUnitSpec
from tools.explorer.generator.retail_extract import extract_retail_address_above, resolve_retail_query
from tools.explorer.generator.stories import AnchorResolver, parse_and_validate_story


def _sample_symbols():
    return {
        "CShip": {
            "id": "CShip",
            "name": "CShip",
            "qualifiedName": "CShip",
            "kind": "class",
            "module": "Common",
            "declaration": {"file": "src/include/Common/Ship.h", "line": 58, "col": 7},
            "definition": {"file": "src/include/Common/Ship.h", "line": 58, "col": 7},
            "body": [58, 120],
            "displayName": "",
        },
        "CShip::SetTarget": {
            "id": "CShip::SetTarget",
            "name": "SetTarget",
            "qualifiedName": "CShip::SetTarget",
            "kind": "method",
            "module": "Common",
            "declaration": {"file": "src/include/Common/Ship.h", "line": 90, "col": 10},
            "definition": {"file": "src/Game/Common/Objects/Ship.cpp", "line": 10, "col": 14},
            "body": [10, 16],
            "displayName": "SetTarget(unsigned int)",
        },
        "Server::DllMain": {
            "id": "Server::DllMain",
            "name": "DllMain",
            "qualifiedName": "DllMain",
            "kind": "function",
            "module": "Server",
            "declaration": {"file": "src/Game/Server/DllMain.cpp", "line": 5, "col": 1},
            "definition": {"file": "src/Game/Server/DllMain.cpp", "line": 5, "col": 1},
            "body": [5, 12],
            "displayName": "DllMain(void*, unsigned long, void*)",
        },
        "Common::DllMain": {
            "id": "Common::DllMain",
            "name": "DllMain",
            "qualifiedName": "DllMain",
            "kind": "function",
            "module": "Common",
            "declaration": {"file": "src/Game/Common/Core/DllMain.cpp", "line": 5, "col": 1},
            "definition": {"file": "src/Game/Common/Core/DllMain.cpp", "line": 5, "col": 1},
            "body": [5, 12],
            "displayName": "DllMain(void*, unsigned long, void*)",
        },
    }


def _sample_files():
    return {
        "src/include/Common/Ship.h": object(),
        "src/Game/Common/Objects/Ship.cpp": object(),
    }


class TestAnchorResolver(unittest.TestCase):
    def setUp(self):
        self.resolver = AnchorResolver(_sample_symbols(), _sample_files())

    def test_exact_symbol(self):
        kind, target, err = self.resolver.resolve("CShip::SetTarget")
        self.assertIsNone(err)
        self.assertEqual(kind, "symbol")
        self.assertEqual(target, "CShip::SetTarget")

    def test_file_path(self):
        kind, target, err = self.resolver.resolve("src/Game/Common/Objects/Ship.cpp")
        self.assertIsNone(err)
        self.assertEqual(kind, "file")
        self.assertEqual(target, "src/Game/Common/Objects/Ship.cpp")

    def test_ambiguous_across_modules_rejected(self):
        kind, target, err = self.resolver.resolve("DllMain")
        self.assertIsNone(target)
        self.assertIn("ambiguous", err or "")

    def test_module_qualified_disambiguates(self):
        kind, target, err = self.resolver.resolve("Server::DllMain")
        self.assertIsNone(err)
        self.assertEqual(kind, "symbol")
        self.assertEqual(target, "Server::DllMain")

    def test_unresolved_anchor(self):
        kind, target, err = self.resolver.resolve("NonExistent::Method")
        self.assertIsNone(target)
        self.assertIn("unresolved", err or "")


class TestStoryValidation(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        ship_cpp = self.root / "src/Game/Common/Objects/Ship.cpp"
        ship_cpp.parent.mkdir(parents=True, exist_ok=True)
        ship_cpp.write_text(
            "\n".join(
                [
                    "// header",
                    "",
                    "",
                    "",
                    "",
                    "",
                    "",
                    "",
                    "// Retail: 0x06295c40",
                    "void CShip::SetTarget(unsigned int id)",
                    "{",
                    "    m_TargetID = id;",
                    "    NotifyTargetChanged();",
                    "    // done",
                    "    return;",
                    "}",
                ]
            ),
            encoding="utf-8",
        )
        self.resolver = AnchorResolver(_sample_symbols(), _sample_files())

    def tearDown(self):
        self.tmp.cleanup()

    def test_valid_story_resolves_excerpts_inline_and_mermaid(self):
        story_p = self.root / "docs/architecture/test-ok.md"
        story_p.parent.mkdir(parents=True, exist_ok=True)
        story_p.write_text(
            """---
title: Test Story
summary: Summary text
audience:
  - contributors
symbols:
  - CShip
  - CShip::SetTarget
pipeline_test: true
---

See [[CShip]] and [[CShip::SetTarget|SetTarget]] in [[src/Game/Common/Objects/Ship.cpp]].

```mermaid
flowchart LR
  A["CShip"] --> B["SetTarget"]
  %% anchor A -> CShip
  %% anchor B -> CShip::SetTarget
```

:::excerpt CShip::SetTarget
from: m_TargetID
to: NotifyTargetChanged
caption: Target update
:::
""",
            encoding="utf-8",
        )
        story, errors = parse_and_validate_story(self.root, story_p, self.resolver)
        self.assertEqual(errors, [])
        self.assertIsNotNone(story)
        assert story is not None
        self.assertTrue(story["pipelineTest"])
        excerpts = [b for b in story["blocks"] if b["type"] == "excerpt"]
        self.assertEqual(len(excerpts), 1)
        self.assertEqual(excerpts[0]["startLine"], 12)
        self.assertEqual(excerpts[0]["endLine"], 13)
        self.assertIn("m_TargetID = id;", excerpts[0]["code"])
        mermaids = [b for b in story["blocks"] if b["type"] == "mermaid"]
        self.assertEqual(len(mermaids), 1)
        self.assertIn("A", mermaids[0]["anchors"])
        self.assertNotIn("%% anchor", mermaids[0]["code"])

    def test_broken_excerpt_inline_and_mermaid_fail_with_diagnostics(self):
        story_p = self.root / "docs/architecture/test-bad.md"
        story_p.parent.mkdir(parents=True, exist_ok=True)
        story_p.write_text(
            """---
title: Broken Story
summary: Summary
audience: [contributors]
symbols: [MissingClass]
---

Broken inline [[DoesNotExist]].

```mermaid
flowchart LR
  X["Bad"]
  %% anchor X -> GhostSymbol
```

:::excerpt CShip::SetTarget
from: PatternThatDoesNotExist
:::
""",
            encoding="utf-8",
        )
        story, errors = parse_and_validate_story(self.root, story_p, self.resolver)
        self.assertIsNone(story)
        formatted = "\n".join(e.format() for e in errors)
        self.assertIn("MissingClass", formatted)
        self.assertIn("DoesNotExist", formatted)
        self.assertIn("GhostSymbol", formatted)
        self.assertIn("PatternThatDoesNotExist", formatted)


class TestRetailAddressLookup(unittest.TestCase):
    def setUp(self):
        self.retail_index = {
            "totalFunctionsTagged": 3,
            "bases": {
                "Common": {
                    "retailBinary": "Common.dll",
                    "imageBase": 0x06260000,
                    "imageBaseHex": "0x06260000",
                    "end": 0x065A4000,
                    "endHex": "0x065a4000",
                    "endEstimated": False,
                    "aliases": ["common.dll"],
                },
                "RP9": {
                    "retailBinary": "rp8.dll",
                    "imageBase": 0x06D00000,
                    "imageBaseHex": "0x06d00000",
                    "end": 0x06D7B000,
                    "endHex": "0x06d7b000",
                    "endEstimated": False,
                    "aliases": ["rp8.dll", "rp8", "rp9.dll", "rp9"],
                },
            },
            "byModule": {
                "Common": [
                    {"address": 0x06295A40, "hex": "0x06295a40", "symbolId": "CEEngine::CEEngine#2", "name": "CEEngine::CEEngine", "file": "src/Game/Common/Equipment/EEngine.cpp", "line": 84},
                    {"address": 0x06295C40, "hex": "0x06295c40", "symbolId": "CEEngine::CEEngine", "name": "CEEngine::CEEngine", "file": "src/Game/Common/Equipment/EEngine.cpp", "line": 40},
                    {"address": 0x06295E40, "hex": "0x06295e40", "symbolId": "CEEngine::~CEEngine", "name": "CEEngine::~CEEngine", "file": "src/Game/Common/Equipment/EEngine.cpp", "line": 98},
                ],
                "RP9": [],
            },
        }

    def test_extract_comment_strict_format(self):
        lines = [
            "// Description",
            "// Retail: 0x06295c40",
            "void Foo() {}",
        ]
        self.assertEqual(extract_retail_address_above(lines, 3), 0x06295C40)

        # Lowercase flag comment or FUN_ mention must NOT be extracted
        lines_ignore = [
            "// retail: 0x2008",
            "// FUN_06295c40",
            "void Bar() {}",
        ]
        self.assertIsNone(extract_retail_address_above(lines_ignore, 3))

    def test_absolute_exact_and_interior_address(self):
        exact = resolve_retail_query("0x06295c40", self.retail_index)
        self.assertEqual(len(exact), 1)
        self.assertEqual(exact[0]["match"]["symbolId"], "CEEngine::CEEngine")
        self.assertEqual(exact[0]["delta"], 0)
        self.assertEqual(exact[0]["matchedBy"], "function_start")

        interior = resolve_retail_query("0x06295c95", self.retail_index)
        self.assertEqual(len(interior), 1)
        self.assertEqual(interior[0]["match"]["symbolId"], "CEEngine::CEEngine")
        self.assertEqual(interior[0]["delta"], 0x55)

    def test_module_plus_offset_and_rp8_alias(self):
        # Common base 0x06260000 + 0x35c50 = 0x06295c50 -> inside CEEngine::CEEngine (0x06295c40)
        res = resolve_retail_query("Common.dll+0x35c50", self.retail_index)
        self.assertEqual(len(res), 1)
        self.assertEqual(res[0]["module"], "Common")
        self.assertEqual(res[0]["queryAddress"], "0x06295c50")
        self.assertEqual(res[0]["match"]["symbolId"], "CEEngine::CEEngine")
        self.assertEqual(res[0]["delta"], 0x10)

        rp8 = resolve_retail_query("rp8+1234", self.retail_index)
        self.assertEqual(len(rp8), 1)
        self.assertEqual(rp8[0]["module"], "RP9")
        self.assertEqual(rp8[0]["queryAddress"], "0x06d01234")
        self.assertIsNone(rp8[0]["match"])


class TestIniExtraction(unittest.TestCase):
    def test_ini_reader_and_target_member_detection(self):
        src = """
void LoadEngine(INIReader& ini)
{
    while (ini.ReadHeader())
    {
        if (ini.IsHeader("Engine"))
        {
            while (ini.ReadValue())
            {
                if (ini.IsValue("max_force"))
                    m_MaxForce = ini.GetValueFloat(0);
                else if (ini.IsValue("linear_drag"))
                    arch->LinearDrag = ini.GetValueFloat(0);
            }
        }
    }
}
"""
        fns = [{"symbolId": "LoadEngine", "name": "LoadEngine", "start": 2, "end": 18}]
        entries = extract_ini_keys_from_text("src/Game/Common/Test.cpp", "Common", src, fns)
        self.assertEqual(len(entries), 3)
        self.assertEqual(entries[0]["kind"], "section")
        self.assertEqual(entries[0]["section"], "Engine")
        self.assertEqual(entries[1]["key"], "max_force")
        self.assertEqual(entries[1]["section"], "Engine")
        self.assertEqual(entries[1]["targetMember"], "m_MaxForce")
        self.assertEqual(entries[1]["functionId"], "LoadEngine")
        self.assertEqual(entries[2]["key"], "linear_drag")
        self.assertEqual(entries[2]["targetMember"], "LinearDrag")
        self.assertEqual(entries[1]["sectionInferred"], False)

    def test_two_pass_section_propagation_and_archetype_stems(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            disp_rel = "src/Game/Common/ArchetypeLoader.cpp"
            eng_rel = "src/Game/Common/EngineArch.cpp"
            deb_rel = "src/Game/Client/Debris.cpp"
            for rp in (disp_rel, eng_rel, deb_rel):
                (root / rp).parent.mkdir(parents=True, exist_ok=True)

            disp_src = """
struct EquipmentKind { const char* Name; int Kind; };
static EquipmentKind g_EquipmentKinds[] = {
    { "Engine", 1 },
    { "Power", 2 },
};
void LoadAll(INIReader& reader)
{
    if (reader.IsHeader("Debris"))
        ReadDebrisArch(&reader);
}
void MatchKinds(INIReader& reader)
{
    for (int i = 0; i < 2; ++i)
    {
        if (reader.IsHeader(g_EquipmentKinds[i].Name))
            break;
    }
}
"""
            eng_src = """
bool Archetype::CEngineArchetype::Read(INIReader& reader)
{
    if (reader.IsValue("max_force"))
        m_MaxForce = reader.GetValueFloat(0);
    return true;
}
"""
            deb_src = """
void ReadDebrisArch(INIReader* reader)
{
    if (reader->IsValue("lifetime"))
        m_Life = reader->GetValueFloat(0);
    if (reader->IsHeader("DebrisDirect"))
    {
        if (reader->IsValue("direct_key"))
            m_Direct = reader->GetValueInt(0);
    }
}
"""
            (root / disp_rel).write_text(disp_src, encoding="utf-8")
            (root / eng_rel).write_text(eng_src, encoding="utf-8")
            (root / deb_rel).write_text(deb_src, encoding="utf-8")

            files = {
                disp_rel: FileRecord(disp_rel, "Common", "", 20, len(disp_src), False, False),
                eng_rel: FileRecord(eng_rel, "Common", "", 8, len(eng_src), False, False),
                deb_rel: FileRecord(deb_rel, "freelancer", "", 12, len(deb_src), False, False),
            }
            symbols = {
                "LoadAll": {
                    "kind": "function",
                    "qualifiedName": "LoadAll",
                    "definition": {"file": disp_rel, "line": 7},
                    "body": [7, 11],
                },
                "Archetype::CEngineArchetype::Read": {
                    "kind": "method",
                    "qualifiedName": "Archetype::CEngineArchetype::Read",
                    "definition": {"file": eng_rel, "line": 2},
                    "body": [2, 7],
                },
                "ReadDebrisArch": {
                    "kind": "function",
                    "qualifiedName": "ReadDebrisArch",
                    "definition": {"file": deb_rel, "line": 2},
                    "body": [2, 12],
                },
            }

            ini = build_ini_index(root, files, symbols)
            by_key = {item["name"]: item for item in ini["items"] if item["kind"] == "key"}

            self.assertEqual(by_key["max_force"]["sections"], ["Engine"])
            self.assertEqual(by_key["max_force"]["occurrences"][0]["section"], "Engine")
            self.assertTrue(by_key["max_force"]["occurrences"][0]["sectionInferred"])

            self.assertEqual(by_key["lifetime"]["sections"], ["Debris"])
            self.assertEqual(by_key["lifetime"]["occurrences"][0]["section"], "Debris")
            self.assertTrue(by_key["lifetime"]["occurrences"][0]["sectionInferred"])

            self.assertEqual(by_key["direct_key"]["sections"], ["DebrisDirect"])
            self.assertFalse(by_key["direct_key"]["occurrences"][0]["sectionInferred"])


class TestModelBuilderUpgrades(unittest.TestCase):
    def _make_repo_with_explorer_meta(self, root: Path):
        exp = root / "tools/explorer"
        data_dir = exp / "data"
        data_dir.mkdir(parents=True, exist_ok=True)
        (data_dir / "module_descriptions.json").write_text('{"groups": {}, "modules": {}}', encoding="utf-8")
        (data_dir / "retail_bases.json").write_text('{"modules": {}}', encoding="utf-8")
        (data_dir / "processes.json").write_text('{"processes": []}', encoding="utf-8")
        return exp

    def test_anonymous_stripping_hoisting_layoutcheck_and_overloads(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            hdr_rel = "src/Engine/RP9/Texture.h"
            (root / hdr_rel).parent.mkdir(parents=True, exist_ok=True)
            hdr_src = """// Texture handle definitions.
//
// Retail: rp8.dll, Texture.h.

#pragma once

// Handle wrapping 2D or cube texture.
struct Rp9TextureHandle
{
    union
    {
        // Cube map texture handle.
        void* CubeTexture;
    };
    enum
    {
        TYPE_CUBE = 1,
    };
};

struct LayoutCheck
{
    int Dummy;
};

struct CEEngine
{
    static CEEngine* Cast(void* p);
    static CEEngine const* Cast(void const* p);
};
"""
            (root / hdr_rel).write_text(hdr_src, encoding="utf-8")

            modules = {
                "RP9": ModuleSpec(
                    name="RP9",
                    guid="G1",
                    kind="dll",
                    project_file="src/Engine/RP9/RP9.vcxproj",
                    source_dir="src/Engine/RP9",
                    group="engine_core",
                    summary="RP9",
                    is_third_party=False,
                    is_resource=False,
                )
            }
            files = {
                hdr_rel: FileRecord(hdr_rel, "RP9", "", 28, len(hdr_src), True, False),
            }

            tu_results = [
                {
                    "module": "RP9",
                    "directIncludes": [],
                    "decls": [
                        {
                            "key": "c:@S@Rp9TextureHandle",
                            "name": "Rp9TextureHandle",
                            "kind": "struct",
                            "where": f"{hdr_rel}:8:8",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                            "body": [8, 19],
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ua",
                            "name": f"(anonymous union at {root / hdr_rel}:10:5)",
                            "kind": "union",
                            "where": f"{hdr_rel}:10:5",
                            "definition": True,
                            "parent": "Rp9TextureHandle",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@Rp9TextureHandle",
                            "parentLoc": f"{hdr_rel}:8:8",
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ua@FI@CubeTexture",
                            "name": "CubeTexture",
                            "kind": "field",
                            "where": f"{hdr_rel}:13:15",
                            "definition": True,
                            "parent": f"(anonymous union at {root / hdr_rel}:10:5)",
                            "parentKind": "union",
                            "parentUsr": "c:@S@Rp9TextureHandle@Ua",
                            "parentLoc": f"{hdr_rel}:10:5",
                            "type": "void *",
                            "offset": 0,
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ea",
                            "name": f"(unnamed enum at {root / hdr_rel}:15:5)",
                            "kind": "enum",
                            "where": f"{hdr_rel}:15:5",
                            "definition": True,
                            "parent": "Rp9TextureHandle",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@Rp9TextureHandle",
                            "parentLoc": f"{hdr_rel}:8:8",
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ea@TYPE_CUBE",
                            "name": "TYPE_CUBE",
                            "kind": "enumerator",
                            "where": f"{hdr_rel}:17:9",
                            "definition": True,
                            "parent": f"(unnamed enum at {root / hdr_rel}:15:5)",
                            "parentKind": "enum",
                            "parentUsr": "c:@S@Rp9TextureHandle@Ea",
                            "parentLoc": f"{hdr_rel}:15:5",
                            "enumValue": 1,
                        },
                        {
                            "key": "c:@S@LayoutCheck",
                            "name": "LayoutCheck",
                            "kind": "struct",
                            "where": f"{hdr_rel}:21:8",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                        },
                        {
                            "key": "c:@S@CEEngine",
                            "name": "CEEngine",
                            "kind": "struct",
                            "where": f"{hdr_rel}:26:8",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                        },
                        {
                            "key": "c:@S@CEEngine@F@Cast#1",
                            "name": "Cast",
                            "kind": "method",
                            "where": f"{hdr_rel}:28:22",
                            "definition": False,
                            "parent": "CEEngine",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@CEEngine",
                            "parentLoc": f"{hdr_rel}:26:8",
                            "displayName": "Cast(void *)",
                        },
                        {
                            "key": "c:@S@CEEngine@F@Cast#2",
                            "name": "Cast",
                            "kind": "method",
                            "where": f"{hdr_rel}:29:28",
                            "definition": False,
                            "parent": "CEEngine",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@CEEngine",
                            "parentLoc": f"{hdr_rel}:26:8",
                            "displayName": "Cast(const void *)",
                        },
                    ],
                    "usrsig": [
                        ["c:@S@Rp9TextureHandle", [f"{hdr_rel}:8:8"]],
                        ["c:@S@Rp9TextureHandle@Ua", [f"{hdr_rel}:10:5"]],
                        ["c:@S@Rp9TextureHandle@Ua@FI@CubeTexture", [f"{hdr_rel}:13:15"]],
                        ["c:@S@Rp9TextureHandle@Ea", [f"{hdr_rel}:15:5"]],
                        ["c:@S@Rp9TextureHandle@Ea@TYPE_CUBE", [f"{hdr_rel}:17:9"]],
                        ["c:@S@LayoutCheck", [f"{hdr_rel}:21:8"]],
                        ["c:@S@CEEngine", [f"{hdr_rel}:26:8"]],
                        ["c:@S@CEEngine@F@Cast#1", [f"{hdr_rel}:28:22"]],
                        ["c:@S@CEEngine@F@Cast#2", [f"{hdr_rel}:29:28"]],
                    ],
                    "refs": [
                        ["c:@S@LayoutCheck", [f"{hdr_rel}:21:8"], [f"{hdr_rel}:21:8", f"{hdr_rel}:22:5"]],
                    ],
                    "usrinfo": [],
                    "bases": [],
                }
            ]

            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 1}, verbose=False)
            syms = model["symbols"]
            for sid in syms:
                self.assertNotIn("(anonymous", sid)
                self.assertNotIn("(unnamed", sid)
                self.assertNotIn(":\\", sid)

            self.assertIn("Rp9TextureHandle::CubeTexture", syms)
            self.assertEqual(syms["Rp9TextureHandle::CubeTexture"]["parentId"], "Rp9TextureHandle")
            self.assertEqual(syms["Rp9TextureHandle::CubeTexture"]["docComment"], "Cube map texture handle.")

            self.assertIn("Rp9TextureHandle::TYPE_CUBE", syms)
            self.assertEqual(syms["Rp9TextureHandle::TYPE_CUBE"]["parentId"], "Rp9TextureHandle")

            parent_fields = [f["name"] for f in syms["Rp9TextureHandle"]["fields"]]
            self.assertIn("CubeTexture", parent_fields)
            self.assertEqual(syms["Rp9TextureHandle"]["fields"][0].get("doc"), "Cube map texture handle.")
            parent_enums = [e["name"] for e in syms["Rp9TextureHandle"]["enumerators"]]
            self.assertIn("TYPE_CUBE", parent_enums)
            self.assertEqual(syms["Rp9TextureHandle"]["docComment"], "Handle wrapping 2D or cube texture.")

            top_names = [c["name"] for c in model["moduleDetails"]["RP9"]["topClasses"]]
            self.assertNotIn("LayoutCheck", top_names)
            self.assertIn("Rp9TextureHandle", top_names)

            search_members = {r["target"]: r["name"] for r in model["searchMembers"]}
            self.assertEqual(search_members["CEEngine::Cast#2"], "CEEngine::Cast(const void *)")

            sanitized = _sanitize_type_spelling(r"union (unnamed at X:\repo\src\include\LuaProfile\LuaProfile.h:19:5)")
            self.assertEqual(sanitized, "union <unnamed>")
            self.assertNotIn("(unnamed", sanitized)
            self.assertNotIn(":\\", sanitized)

    def test_static_include_resolution_for_guarded_headers(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            inc_common = root / "src/include/Common"
            al_dir = root / "src/Engine/Alchemy"
            inc_common.mkdir(parents=True, exist_ok=True)
            al_dir.mkdir(parents=True, exist_ok=True)

            hdr_al_int = "src/Engine/Alchemy/AlchemyInternal.h"
            hdr_al_draw = "src/Engine/Alchemy/AlDrawContext.h"
            hdr_equip = "src/include/Common/Equip.h"
            (root / hdr_al_int).write_text("#pragma once\n", encoding="utf-8")
            (root / hdr_equip).write_text("#pragma once\n", encoding="utf-8")
            (root / hdr_al_draw).write_text(
                '#pragma once\n#include "AlchemyInternal.h"\n#include "Common/Equip.h"\n',
                encoding="utf-8",
            )

            modules = {
                "alchemy": ModuleSpec(
                    name="alchemy",
                    guid="G1",
                    kind="dll",
                    project_file="src/Engine/Alchemy/Alchemy.vcxproj",
                    source_dir="src/Engine/Alchemy",
                    group="engine_core",
                    summary="alchemy",
                    is_third_party=False,
                    is_resource=False,
                    tus=[
                        TranslationUnitSpec(
                            module="alchemy",
                            path="src/Engine/Alchemy/AlDrawContext.cpp",
                            abs_path=str(al_dir / "AlDrawContext.cpp"),
                            defines=[],
                            include_dirs=[str(root / "src/include")],
                            is_third_party=False,
                        )
                    ],
                ),
                "Common": ModuleSpec(
                    name="Common",
                    guid="G2",
                    kind="dll",
                    project_file="src/Game/Common/Common.vcxproj",
                    source_dir="src/Game/Common",
                    group="game",
                    summary="Common",
                    is_third_party=False,
                    is_resource=False,
                ),
            }
            files = {
                hdr_al_int: FileRecord(hdr_al_int, "alchemy", "", 1, 13, True, False),
                hdr_al_draw: FileRecord(hdr_al_draw, "alchemy", "", 3, 72, True, False),
                hdr_equip: FileRecord(hdr_equip, "Common", "", 1, 13, True, False),
            }

            model = assemble_model(root, exp, modules, files, [], {"totalTus": 0}, verbose=False)
            self.assertEqual(
                sorted(model["directIncludes"][hdr_al_draw]),
                sorted([hdr_al_int, hdr_equip]),
            )
            self.assertIn(hdr_al_draw, model["includedBy"][hdr_al_int])
            self.assertIn(hdr_al_draw, model["includedBy"][hdr_equip])

    def test_file_header_and_symbol_doc_extraction(self):
        src = """// The power plant and the engine: CEPower and CEEngine.
//
// Second summary paragraph.
// ----------------------------------------
// Retail: Common.dll, classes CEPower and CEEngine.

#pragma once

// Engine equipment controller.
// Applies thrust each physics step.
// Retail: 0x06295c40
class CEEngine
{
public:
    virtual ~CEEngine();
};
"""
        doc, retail_origin = extract_file_header_doc(src)
        self.assertEqual(
            doc,
            "The power plant and the engine: CEPower and CEEngine.\n\nSecond summary paragraph.",
        )
        self.assertEqual(retail_origin, "Common.dll, classes CEPower and CEEngine.")

        # Bare hex address at file top should NOT populate retailOrigin
        bare_src = "// Helper module.\n// Retail: 0x06295c40\nvoid Foo() {}\n"
        bare_doc, bare_origin = extract_file_header_doc(bare_src)
        self.assertEqual(bare_doc, "Helper module.")
        self.assertIsNone(bare_origin)

        lines = src.splitlines()
        sym = {
            "declaration": {"file": "EngineEquip.h", "line": 12, "col": 7},
            "definition": {"file": "EEngine.cpp", "line": 10, "col": 1},
            "body": [10, 12],
        }
        sym_doc = extract_symbol_doc_comment(sym, lambda _f: lines)
        self.assertEqual(
            sym_doc,
            "Engine equipment controller. Applies thrust each physics step.",
        )

        # Fallback to definition when declaration has no doc comment
        cpp_lines = [
            "// Destroys the engine instance.",
            "// Retail: 0x06295e40",
            "CEEngine::~CEEngine()",
            "{",
            "}",
        ]
        dtor_sym = {
            "declaration": {"file": "EngineEquip.h", "line": 15, "col": 13},
            "definition": {"file": "EEngine.cpp", "line": 3, "col": 11},
            "body": [3, 5],
        }

        def get_l(p):
            return lines if p == "EngineEquip.h" else cpp_lines

        self.assertEqual(extract_symbol_doc_comment(dtor_sym, get_l), "Destroys the engine instance.")

        # Verify write_model_shards emits docComment + retailOrigin on FileDetail and docComment in compact_sym
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            out_dir = root / "out"
            hdr = "src/include/Common/EngineEquip.h"
            (root / hdr).parent.mkdir(parents=True, exist_ok=True)
            (root / hdr).write_text(src, encoding="utf-8")
            modules = {
                "Common": ModuleSpec(
                    name="Common",
                    guid="G1",
                    kind="dll",
                    project_file="src/Game/Common/Common.vcxproj",
                    source_dir="src/Game/Common",
                    group="game",
                    summary="Common",
                    is_third_party=False,
                    is_resource=False,
                )
            }
            files = {hdr: FileRecord(hdr, "Common", "include/Common", 16, len(src), True, False)}
            tu_results = [
                {
                    "module": "Common",
                    "directIncludes": [],
                    "decls": [
                        {
                            "key": "c:@S@CEEngine",
                            "name": "CEEngine",
                            "kind": "class",
                            "where": f"{hdr}:12:7",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                            "body": [12, 16],
                        }
                    ],
                    "usrsig": [["c:@S@CEEngine", [f"{hdr}:12:7"]]],
                    "refs": [],
                    "usrinfo": [],
                    "bases": [],
                }
            ]
            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 1}, verbose=False)
            write_model_shards(root, out_dir, files, model, verbose=False)

            import json

            file_json = json.loads((out_dir / "files" / (hdr + ".json")).read_text(encoding="utf-8"))
            self.assertEqual(
                file_json["docComment"],
                "The power plant and the engine: CEPower and CEEngine.\n\nSecond summary paragraph.",
            )
            self.assertEqual(file_json["retailOrigin"], "Common.dll, classes CEPower and CEEngine.")

            sym_shard = json.loads((out_dir / "symbols/Common.json").read_text(encoding="utf-8"))
            self.assertEqual(
                sym_shard["CEEngine"]["docComment"],
                "Engine equipment controller. Applies thrust each physics step.",
            )


if __name__ == "__main__":
    unittest.main()
