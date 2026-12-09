# Architecture guides

This directory holds written architecture guides rendered by the Freelancer Code Explorer (`tools/explorer/`). Extracted facts (modules, files, symbols, inheritance, cross-references, INI keys, retail addresses) live in the generator output; explanations live here as Markdown files and are joined with the extracted model at build time.

Every code reference in a guide is anchored by symbol name or repository file path, never by line number. The build resolves every anchor against the current source tree and fails if any symbol, file, or excerpt pattern no longer matches.

## Guide format

Each guide is a Markdown file `docs/architecture/<slug>.md` with YAML front matter:

```yaml
---
title: Engine equipment and cruise state
summary: How CEEngine attaches to a ship, registers as a physics controller, and drives normal and cruise thrust.
audience:
  - contributors
  - modders
symbols:
  - CEEngine
  - CPhysControllerEquip
  - CInternalEquip
  - Archetype::CEngineArchetype
depends_on: []
pipeline_test: false
---
```

Required front-matter fields:
- `title`: short article title.
- `summary`: one-sentence summary shown on the guide index page.
- `audience`: list containing one or more of `contributors`, `modders`.
- `symbols`: list of primary symbol anchors this article explains. Each entry is validated against the extracted model and linked on the symbol page.
- `depends_on` (optional): list of guide slugs a reader should read first.
- `pipeline_test` (optional, default `false`): marks a placeholder guide used only to exercise the build pipeline.

### Inline symbol and file links

Refer to a symbol or file in prose with double brackets:

- `[[CShip::SetTarget]]` renders as a link to the symbol page for `CShip::SetTarget`.
- `[[CShip::SetTarget|SetTarget]]` uses a shorter display label while still validating `CShip::SetTarget`.
- `[[Common::CShip]]` disambiguates a symbol name that exists in more than one module.
- `[[src/Game/Common/Equipment/EEngine.cpp]]` renders as a link to the file view.

### Code excerpts by symbol

Embed live source code from the repository with a `:::excerpt` block:

```markdown
:::excerpt CEEngine::CEEngine
from: BuildNozzleHPName
to: EnableController
caption: Exhaust nozzle enumeration and initial activation in CEEngine::CEEngine
:::
```

- The target after `:::excerpt` is a symbol anchor (function, method, constructor, class, struct, enum) or a repository-relative file path.
- Without `from:` and `to:`, the directive embeds the entire definition body of the symbol.
- With `from:` and `to:` (regular expressions matched within the symbol's body), the directive embeds the inclusive line range from the first match of `from:` to the first subsequent match of `to:`.
- The rendered block shows the resolved file path and line numbers and links directly to the file view.
- If the symbol is missing or either pattern fails to match, the build and validator exit with an error naming the guide file and directive.

### Diagrams with symbol-linked nodes

Use standard fenced `mermaid` code blocks (`flowchart` or `sequenceDiagram`) and attach symbol anchors with `%% anchor` comments:

```markdown
```mermaid
flowchart LR
  Ctor["CEEngine::CEEngine"] --> Act["CEquip::Activate"]
  Act --> En["CEEngine::EnableController"]
  %% anchor Ctor -> CEEngine::CEEngine
  %% anchor Act -> CEquip::Activate
  %% anchor En -> CEEngine::EnableController
```
```

- Every `%% anchor <nodeId> -> <symbolOrFile>` line is validated against the extracted model.
- The comment lines are stripped before Mermaid renders the diagram; the explorer binds click handlers on each anchored node to open the corresponding symbol or file page.

### Images and video (`:::media` and inline images)

Store visual assets (diagrams, screenshots, animated GIFs, and short video clips) under `docs/architecture/media/<guide-slug>/...`. Supported image formats are `.png`, `.webp`, `.jpg`, `.jpeg`, `.svg`, and `.gif` (`mediaKind: "image"`). Supported video formats are `.webm` and `.mp4` (`mediaKind: "video"`).

Embed a captioned image or video clip with a `:::media` block:

```markdown
:::media media/<slug>/example.png
caption: Hardpoint mount layout on CShip
alt: Diagram showing internal and external hardpoints on CShip
symbols: [CShip, EquipManager]
recipe: tools/explorer/captures/example.py
:::
```

- The path after `:::media` must be relative to `docs/architecture/` and live inside `docs/architecture/` (external URLs and `..` paths escaping `docs/architecture/` are rejected).
- `caption:` (optional) displays a caption below the viewer.
- `alt:` (optional) sets alternative text; when omitted, it falls back to `caption` or the file name.
- `symbols:` (optional) accepts an inline `[SymA, SymB]` list or a YAML `- SymA` list, resolving each anchor and linking the guide from those symbol pages.
- `recipe:` (optional) names a repository-relative capture or generation script path.
- Inline Markdown images (`![alt](media/<slug>/example.png)`) are also supported in prose outside code spans; the generator validates that the target file exists under `docs/architecture/` and rewrites its URL to `./data/guides/...`.
- Build and validation check every referenced media file on disk, every `symbols` anchor, and every `recipe` path.

### Frame dissections (`:::frame`)

Embed an interactive draw-by-draw frame dissection capture bundle stored under `docs/architecture/media/<guide-slug>/<capture-name>/`:

```markdown
:::frame media/<slug>/<capture-name>/frame.json
caption: One frame of New York space, broken down by render stage and draw call
recipe: tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini
stage: s03
:::
```

- The target path after `:::frame` must point to a `frame.json` file relative to `docs/architecture/` inside `docs/architecture/`.
- `caption:` (optional) displays a caption below the frame viewer.
- `recipe:` (optional) names a repository-relative capture scenario or script path, validated to exist on disk.
- `stage:` (optional) selects the initially active stage id; the generator verifies that the id exists in `stages`.
- Validation checks that `kind` is `"fl-frame-capture"`, `schemaVersion` is `1`, `capture.drawCount` and `capture.stageCount` match `draws` and `stages`, every referenced asset (`capture.final`, `capture.assemblyVideo` when non-null, each `stage.image`, and each `draw.thumb` and `draw.mask`) is relative inside the bundle directory and exists on disk, and no string in `frame.json` contains an absolute or drive-letter host path.
- At build time, the generator resolves stack frame `function` names (falling back to `file` and `line` when needed) and stage `dominantCallers` against the extracted symbol model, publishes an enriched copy of `frame.json` with `symbolId` links to the output `guides/` directory without modifying the source file, copies all bundle assets, and adds resolved symbols to guide backlinks.

## Recommended article template (Phase 2)

Every guide in Phase 2 follows this five-section structure:

1. **Purpose** — What the mechanism is for and which processes or modules participate.
2. **How it works** — Control flow and data flow with one Mermaid flow or sequence diagram whose code nodes carry symbol anchors.
3. **Where it lives** — Key classes, interfaces, and files, illustrated with `:::excerpt` blocks for the concrete code paths.
4. **Data files and modding hooks** — Which INI sections, keys, or resource files influence the mechanism, with conditions and effects.
5. **Differences from the original** — Where the port behaves differently from the original game (if it does), linking to `docs/deviations.md` or `docs/retail_bugs_fixed.md`. Omit or state explicitly when behaviour matches the original.

### Prose rules

All guides follow the repository's documentation style:

- Write in sober, plain technical prose in the present tense.
- State facts with their condition and effect ("When `flags` contains `NO_DYNAMICS`, `Update` skips waking the controller").
- Do not write storytelling, narrative framing, rhetorical contrasts ("not X, but Y", "unlike modern engines"), or emphasis words ("crucial", "powerful", "cleanly", "interestingly").
- Do not write history, dates, or how a fact was discovered.
- Refer to symbols by their current names in `src/`. Mention original names or addresses only when stating what the original binary does.

## Validating guides

Before committing a guide change, validate all guides without rebuilding the web application:

```powershell
python -m tools.explorer.generator validate-guides
```

(`validate-stories` remains accepted as a compatibility alias.) The command exits with code 0 when every front-matter symbol, inline `[[...]]` link, `:::excerpt` block, `:::media` block, `:::frame` bundle, inline image, `recipe:` path, and Mermaid `%% anchor` resolves without error.
