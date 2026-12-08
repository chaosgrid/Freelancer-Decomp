# Architecture stories

This directory holds written architecture articles ("stories") rendered by the Freelancer Code Explorer (`tools/explorer/`). Extracted facts (modules, files, symbols, inheritance, cross-references, INI keys, retail addresses) live in the generator output; explanations live here as Markdown files and are joined with the extracted model at build time.

Every code reference in a story is anchored by symbol name or repository file path, never by line number. The build resolves every anchor against the current source tree and fails if any symbol, file, or excerpt pattern no longer matches.

## Story format

Each story is a Markdown file `docs/architecture/<slug>.md` with YAML front matter:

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
- `summary`: one-sentence summary shown on the story index page.
- `audience`: list containing one or more of `contributors`, `modders`.
- `symbols`: list of primary symbol anchors this article explains. Each entry is validated against the extracted model and linked on the symbol page.
- `depends_on` (optional): list of story slugs a reader should read first.
- `pipeline_test` (optional, default `false`): marks a placeholder story used only to exercise the build pipeline.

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
- If the symbol is missing or either pattern fails to match, the build and validator exit with an error naming the story file and directive.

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

## Recommended article template (Phase 2)

Every story in Phase 2 follows this five-section structure:

1. **Purpose** — What the mechanism is for and which processes or modules participate.
2. **How it works** — Control flow and data flow with one Mermaid flow or sequence diagram whose code nodes carry symbol anchors.
3. **Where it lives** — Key classes, interfaces, and files, illustrated with `:::excerpt` blocks for the concrete code paths.
4. **Data files and modding hooks** — Which INI sections, keys, or resource files influence the mechanism, with conditions and effects.
5. **Differences from the original** — Where the port behaves differently from the original game (if it does), linking to `docs/deviations.md` or `docs/retail_bugs_fixed.md`. Omit or state explicitly when behaviour matches the original.

### Prose rules

All stories follow the repository's documentation style:

- Write in sober, plain technical prose in the present tense.
- State facts with their condition and effect ("When `flags` contains `NO_DYNAMICS`, `Update` skips waking the controller").
- Do not write storytelling, narrative framing, rhetorical contrasts ("not X, but Y", "unlike modern engines"), or emphasis words ("crucial", "powerful", "cleanly", "interestingly").
- Do not write history, dates, or how a fact was discovered.
- Refer to symbols by their current names in `src/`. Mention original names or addresses only when stating what the original binary does.

## Validating stories

Before committing a story change, validate all stories without rebuilding the web application:

```powershell
python -m tools.explorer.generator validate-stories
```

The command exits with code 0 when every front-matter symbol, inline `[[...]]` link, `:::excerpt` block, and Mermaid `%% anchor` resolves cleanly.
