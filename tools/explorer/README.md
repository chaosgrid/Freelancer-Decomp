# Freelancer Code Explorer

Interactive static web explorer for the Freelancer C++ codebase: process/module dependency graph, subsystem trees, syntax-highlighted source with clickable symbol links, class hierarchies, cross-module symbol references, mechanically extracted INI data keys, retail address lookup, and build-validated architecture guides with interactive draw-by-draw frame dissections.

## Quick start (offline, no Node.js or pip packages required)

The compiled web UI shell is committed under `tools/explorer/ui/`, and the Python generator uses only the Python standard library plus Visual Studio's bundled `libclang.dll`.

**One-click launcher (Windows):**
Double-click `tools/explorer/open.bat`. If the code model has not been extracted yet, it runs extraction automatically, then starts a local HTTP server on `127.0.0.1` and opens your browser.

**Or from a terminal at the repository root (`fl-decomp/`):**

```powershell
# 1. Extract the code model and validate guides (cached per TU under tools/explorer/.cache/tu/)
python -m tools.explorer.generator extract

# 2. Start the local server and open in your browser
python -m tools.explorer.generator serve
```

Optional `extract` flags:
- `--jobs N`: set parallel libclang worker count (defaults to `cpu_count - 2`).
- `--only Common,Server`: extract only a subset of modules for fast iteration.
- `--out DIR`: write JSON shards to a custom directory (default: `tools/explorer/web/public/data`).
- `--cache DIR`: override per-TU cache directory.

Optional `serve` flags:
- `--port 8080`: bind a specific localhost port (default `0` picks a free port).
- `--no-browser`: start the server without launching a browser tab.
- `--extract-if-missing`: run `extract` first when `overview.json` is not present.

## Validating architecture guides (fast check)

Validate all Markdown guides under `docs/architecture/` (front matter, inline `[[...]]` links, `:::excerpt` blocks, `:::media` blocks, `:::frame` dissection bundles, inline images, and Mermaid `%% anchor` nodes) without rebuilding the web UI:

```powershell
python -m tools.explorer.generator validate-guides
```

(`validate-stories` remains accepted as a compatibility alias.) If extracted symbol shards already exist under `tools/explorer/web/public/data/`, validation runs in under two seconds. Otherwise it runs the cached libclang extraction first. Pass `--reparse` to force re-checking against current sources.

## Running unit tests

```powershell
python -m unittest discover -s tools/explorer/generator/tests -v
```

## Developing the web UI (Node.js 20+ required only when editing `tools/explorer/web/src/`)

Only needed if you modify the Svelte/TypeScript frontend:

```powershell
npm --prefix tools/explorer/web install
npm --prefix tools/explorer/web run dev    # live-reload dev server
npm --prefix tools/explorer/web run check  # TypeScript + Svelte type check
npm --prefix tools/explorer/web run build  # rebuilds committed tools/explorer/ui/
```

## Layout

```text
tools/explorer/
  open.bat                     Double-click Windows launcher (extract if needed + local server)
  ui/                          Committed prebuilt static UI shell (index.html + assets/)
  data/                        Committed metadata tables
    module_descriptions.json   Short module summaries and overview grouping
    processes.json             Client / dedicated server / list server module lists
    retail_bases.json          Original PE ImageBase and load ranges per module
  generator/                   Python extractor, local server, guide validator, and unit tests
    projects.py                Solution (.sln) and .vcxproj parser
    clang_extract.py           ctypes libclang AST extractor with content-hash TU cache
    retail_extract.py          // Retail: 0x... extractor and address/offset resolver
    ini_extract.py             Mechanical INIReader / IProfileParser key extractor
    model_builder.py           Sharded versioned JSON model assembler
    guides.py                  Markdown guide parser, excerpt/media/frame resolver, anchor validator
    cli.py                     CLI entry point (`extract`, `validate-guides`, `serve`)
    tests/                     Unit tests
  web/                         Vite + TypeScript + Svelte 5 frontend source
```

## Added packages

- **Python**: none locally (pure standard library + `ctypes` against Visual Studio's `libclang.dll`). In GitHub Actions CI, `libclang` is installed from PyPI if Visual Studio's `libclang.dll` is not present on the runner.
- **npm (`tools/explorer/web/package.json`)**:
  - Runtime: `cytoscape`, `cytoscape-elk`, `elkjs`, `shiki`, `minisearch`, `mermaid`, `marked`, `@fontsource/rajdhani`, `@fontsource/inter`, `@fontsource/jetbrains-mono` (fonts bundled into `ui/assets/`, no font CDN at run time; headings use Agency FB when it is installed locally, otherwise Rajdhani).
  - Dev/build: `svelte`, `@sveltejs/vite-plugin-svelte`, `svelte-check`, `vite`, `typescript`, `tslib`, `@types/cytoscape`.

## Publishing to GitHub Pages

The workflow `.github/workflows/explorer.yml` implements **option (a): full extraction in CI with caching**:

1. Runs on `windows-latest`, which includes MSVC STL, ATL/MFC, and Windows 10/11 SDK headers.
2. Locates `libclang.dll` from Visual Studio (or installs the PyPI `libclang` wheel if absent) and passes MSVC/SDK include paths explicitly via `-isystem`, so extraction does not require the v145 MSBuild toolset.
3. Restores and saves the per-TU gzipped content-hash cache (`tools/explorer/.cache/tu`) with `actions/cache`.
4. Validates all guides under `docs/architecture/` (and copies referenced media assets), builds the UI shell, combines it with the extracted `data/` shards, and deploys to GitHub Pages with `actions/deploy-pages`.

### One-time repository setup

1. In GitHub repository **Settings -> Pages**, set **Build and deployment -> Source** to **GitHub Actions**.
2. Push to the default branch (`master`) or trigger the **Build and Deploy Code Explorer** workflow manually from the **Actions** tab.
