<script lang="ts">
  import ModuleGraph from '../components/ModuleGraph.svelte';
  import Logo from '../components/Logo.svelte';
  import { loadModuleDetail } from '../lib/data';
  import { moduleHref, navigate, symbolHref } from '../lib/router';
  import type { ModuleDetail, OverviewData, OverviewModule, ProcessInfo } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    overview,
    initialProcess,
    theme,
  }: {
    overview: OverviewData;
    initialProcess?: string;
    theme: Theme;
  } = $props();

  let selectedProcessId = $state<string>('all');
  let collapseResources = $state(true);
  // Third-party stays expanded: there are only two such modules (zlib, qhull), each linked
  // directly by one engine or game module.
  let collapseThirdParty = $state(false);
  let collapsePlugins = $state(true);
  let hideImpliedEdges = $state(true);
  let edgeMode = $state<'build' | 'runtime' | 'all'>('build');
  let selectedModuleName = $state<string | null>(null);
  let selectedEdge = $state<{ source: string; target: string } | null>(null);
  let edgeSourceDetail = $state<ModuleDetail | null>(null);
  let edgeLoading = $state(false);
  let edgeError = $state<string | null>(null);
  let tableFilter = $state('');

  $effect(() => {
    if (initialProcess && overview.processes.some((p) => p.id === initialProcess)) {
      selectedProcessId = initialProcess;
    }
  });

  $effect(() => {
    const edge = selectedEdge;
    edgeSourceDetail = null;
    edgeError = null;
    if (!edge) {
      edgeLoading = false;
      return;
    }
    edgeLoading = true;
    let cancelled = false;
    loadModuleDetail(edge.source)
      .then((d) => {
        if (!cancelled) edgeSourceDetail = d;
      })
      .catch((e) => {
        if (!cancelled) edgeError = e instanceof Error ? e.message : String(e);
      })
      .finally(() => {
        if (!cancelled) edgeLoading = false;
      });
    return () => {
      cancelled = true;
    };
  });

  let activeProcess = $derived<ProcessInfo | null>(
    selectedProcessId === 'all'
      ? null
      : (overview.processes.find((p) => p.id === selectedProcessId) ?? null)
  );

  let selectedMod = $derived<OverviewModule | null>(
    selectedModuleName ? (overview.modules.find((m) => m.name === selectedModuleName) ?? null) : null
  );

  let edgeSummary = $derived.by(() => {
    if (!selectedEdge) return null;
    const srcMod = overview.modules.find((m) => m.name === selectedEdge!.source);
    return srcMod?.dependencies.find((d) => d.target === selectedEdge!.target) ?? null;
  });

  let edgeDetail = $derived.by(() => {
    if (!selectedEdge || !edgeSourceDetail || edgeSourceDetail.name !== selectedEdge.source) {
      return null;
    }
    return edgeSourceDetail.outgoingDeps.find((d) => d.target === selectedEdge!.target) ?? null;
  });

  let incomingToSelected = $derived(
    selectedMod
      ? overview.modules.filter((m) => m.dependencies.some((d) => d.target === selectedMod!.name))
      : []
  );

  let filteredModules = $derived.by(() => {
    const allowed = activeProcess
      ? new Set([
          ...activeProcess.linkedModules,
          ...activeProcess.dacomLibraries,
          ...activeProcess.runtimeLoadedModules,
          ...activeProcess.staticLibraries,
        ])
      : null;
    const q = tableFilter.trim().toLowerCase();
    return overview.modules
      .filter((m) => !allowed || allowed.has(m.name))
      .filter(
        (m) =>
          !q ||
          m.name.toLowerCase().includes(q) ||
          m.summary.toLowerCase().includes(q) ||
          (m.retailBinary ?? '').toLowerCase().includes(q)
      )
      .sort((a, b) => {
        const ga = overview.groups[a.group]?.order ?? 99;
        const gb = overview.groups[b.group]?.order ?? 99;
        if (ga !== gb) return ga - gb;
        return b.lineCount - a.lineCount;
      });
  });

  function badgeClass(m: OverviewModule): string {
    if (m.isThirdParty) return 'badge-tp';
    if (m.isResource) return 'badge-res';
    return `badge-${m.kind}`;
  }
</script>

<div class="overview-page">
  <section class="hero">
    <div class="hero-main">
      <div class="hero-brand">
        <Logo size={44} wordmark={false} />
        <span class="eyebrow amber">Sirius Sector / Source Map</span>
      </div>
      <h1>Freelancer Architecture Overview</h1>
      <p class="hero-lead">
        Interactive map of the 32-bit C++ reimplementation: processes, binaries, subsystems, files, symbols, INI data keys, and retail addresses.
      </p>
      <div class="hero-actions">
        <a class="btn btn-primary" href="#/search">Search the code</a>
        <a class="btn btn-outline" href="#/guides">Read the guides</a>
      </div>
    </div>
    <div class="stat-grid">
      <div class="stat card">
        <span class="stat-val">{overview.stats.moduleCount}</span>
        <span class="stat-lbl">Modules</span>
      </div>
      <div class="stat card">
        <span class="stat-val">{overview.stats.fileCount.toLocaleString()}</span>
        <span class="stat-lbl">Files</span>
      </div>
      <div class="stat card">
        <span class="stat-val">{overview.stats.symbolCount.toLocaleString()}</span>
        <span class="stat-lbl">Symbols</span>
      </div>
      <div class="stat card">
        <span class="stat-val">{overview.stats.iniKeyCount.toLocaleString()}</span>
        <span class="stat-lbl">INI Keys</span>
      </div>
      <div class="stat card">
        <span class="stat-val">{overview.stats.lineCount.toLocaleString()}</span>
        <span class="stat-lbl">Lines</span>
      </div>
    </div>
  </section>

  <section class="card process-panel">
    <div class="process-row">
      <span class="eyebrow process-label">Process</span>
      <div class="process-bar">
        <button
          class="btn"
          class:active={selectedProcessId === 'all'}
          onclick={() => { selectedProcessId = 'all'; }}
        >
          All binaries ({overview.modules.length})
        </button>
        {#each overview.processes as proc}
          <button
            class="btn"
            class:active={selectedProcessId === proc.id}
            onclick={() => { selectedProcessId = proc.id; }}
          >
            {proc.name}
          </button>
        {/each}
      </div>
    </div>

    {#if activeProcess}
      <div class="proc-desc">
        <strong>{activeProcess.name}:</strong> {activeProcess.description}
        <div class="proc-counts muted">
          Linked: {activeProcess.linkedModules.length} · DACOM chain: {activeProcess.dacomLibraries.length} · Runtime loaded: {activeProcess.runtimeLoadedModules.length}
        </div>
      </div>
    {/if}
  </section>

  <section class="graph-layout">
    <div class="card graph-card">
      <div class="card-header">
        <h2>Module Dependency Graph</h2>
        <div class="toolbar">
          <label class="toggle">
            <input type="checkbox" bind:checked={collapseResources} />
            Collapse Resource DLLs
          </label>
          <label class="toggle">
            <input type="checkbox" bind:checked={collapseThirdParty} />
            Collapse Third-Party
          </label>
          <label class="toggle" title="Engine and media DLLs that only DACOM loads at run time">
            <input type="checkbox" bind:checked={collapsePlugins} />
            Collapse DACOM plugins
          </label>
          <label class="toggle" title="Hide a link when a longer chain of links already implies it">
            <input type="checkbox" bind:checked={hideImpliedEdges} />
            Hide implied links
          </label>
          <select class="input compact" bind:value={edgeMode} aria-label="Dependency edge filter">
            <option value="build">Edges: Project / Link only</option>
            <option value="runtime">Edges: Build + Runtime load</option>
            <option value="all">Edges: All (+ Cross-module symbols)</option>
          </select>
        </div>
      </div>

      <ModuleGraph
        modules={overview.modules}
        groups={overview.groups}
        {activeProcess}
        {collapseResources}
        {collapseThirdParty}
        {collapsePlugins}
        {hideImpliedEdges}
        {edgeMode}
        selectedModule={selectedModuleName}
        {selectedEdge}
        {theme}
        onSelectModule={(name) => {
          selectedModuleName = name;
          if (name) selectedEdge = null;
        }}
        onSelectEdge={(edge) => {
          selectedEdge = edge;
          if (edge) selectedModuleName = null;
        }}
        onExpandCollapsed={(which) => {
          if (which === 'resources') collapseResources = false;
          else if (which === 'third_party') collapseThirdParty = false;
          else if (which === 'plugins') collapsePlugins = false;
        }}
        onOpenModule={(name) => navigate({ view: 'module', module: name })}
      />

      <div class="legend">
        <span><i class="swatch sw-exe"></i> Executable</span>
        <span><i class="swatch sw-dll"></i> DLL</span>
        <span><i class="swatch sw-tp"></i> Third-Party / Static lib</span>
        <span><i class="swatch sw-res"></i> Resource DLL</span>
        <span><i class="line-swatch ls-build"></i> Link / Project ref</span>
        <span><i class="line-swatch ls-rt"></i> Runtime load (DACOM / LoadLibrary)</span>
        <span><i class="line-swatch ls-sym"></i> Cross-module symbol ref</span>
      </div>
    </div>

    <aside class="card inspector">
      <div class="card-header">
        {#if selectedMod}
          <h2>{selectedMod.name}</h2>
          <a class="btn active" href={moduleHref(selectedMod.name)}>Open module →</a>
        {:else if selectedEdge}
          <h2 class="edge-title mono">
            <a href={moduleHref(selectedEdge.source)}>{selectedEdge.source}</a>
            <span class="faint"> → </span>
            <a href={moduleHref(selectedEdge.target)}>{selectedEdge.target}</a>
          </h2>
        {:else}
          <h2>Module Inspector</h2>
        {/if}
      </div>
      <div class="card-body">
        {#if selectedMod}
          <div class="badge-row">
            <span class="badge {badgeClass(selectedMod)}">{selectedMod.kind.toUpperCase()}</span>
            {#if selectedMod.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
            {#if selectedMod.isResource}<span class="badge badge-res">resource-only</span>{/if}
            {#if selectedMod.retailBinary}
              <span class="badge badge-neutral mono">
                {selectedMod.retailBinary} @ {selectedMod.retailImageBase}
              </span>
            {/if}
          </div>

          <p class="summary-text">{selectedMod.summary || 'No description yet.'}</p>

          <dl class="kv">
            <dt>Project</dt>
            <dd class="mono">{selectedMod.projectFile}</dd>
            <dt>Size</dt>
            <dd>{selectedMod.fileCount} files · {selectedMod.lineCount.toLocaleString()} lines · {selectedMod.tuCount} TUs</dd>
            <dt>Symbols</dt>
            <dd>{selectedMod.symbolCount.toLocaleString()} total ({selectedMod.classCount} types)</dd>
          </dl>

          <div class="dep-section">
            <h3>Depends on ({selectedMod.dependencies.length})</h3>
            {#if selectedMod.dependencies.length === 0}
              <p class="faint">None</p>
            {:else}
              <ul class="dep-list">
                {#each selectedMod.dependencies as dep}
                  <li>
                    <a href={moduleHref(dep.target)} class="mono">{dep.target}</a>
                    <span class="dep-tags">
                      {#each dep.kinds as k}
                        <span class="badge badge-neutral">{k}</span>
                      {/each}
                      {#if dep.symbolRefCount > 0}
                        <span class="faint">({dep.symbolRefCount.toLocaleString()} refs)</span>
                      {/if}
                    </span>
                  </li>
                {/each}
              </ul>
            {/if}
          </div>

          <div class="dep-section">
            <h3>Used by ({incomingToSelected.length})</h3>
            {#if incomingToSelected.length === 0}
              <p class="faint">None</p>
            {:else}
              <ul class="dep-list">
                {#each incomingToSelected as inc}
                  {@const edge = inc.dependencies.find((d) => d.target === selectedMod!.name)}
                  <li>
                    <a href={moduleHref(inc.name)} class="mono">{inc.name}</a>
                    <span class="dep-tags">
                      {#if edge}
                        {#each edge.kinds as k}
                          <span class="badge badge-neutral">{k}</span>
                        {/each}
                      {/if}
                    </span>
                  </li>
                {/each}
              </ul>
            {/if}
          </div>
        {:else if selectedEdge}
          {@const kinds = edgeDetail?.kinds ?? edgeSummary?.kinds ?? []}
          {@const refCount = edgeDetail?.symbolRefCount ?? edgeSummary?.symbolRefCount ?? 0}
          {@const topSymbols = edgeDetail?.topSymbols ?? []}
          <div class="badge-row">
            {#each kinds as k}
              <span class="badge badge-neutral">{k}</span>
            {/each}
            <span class="badge badge-dll">
              {refCount.toLocaleString()} symbol {refCount === 1 ? 'ref' : 'refs'}
            </span>
          </div>

          <p class="summary-text muted">
            Dependency from <a href={moduleHref(selectedEdge.source)} class="mono">{selectedEdge.source}</a>
            to <a href={moduleHref(selectedEdge.target)} class="mono">{selectedEdge.target}</a>.
          </p>

          <div class="dep-section">
            <h3>Referenced symbols in {selectedEdge.target} ({topSymbols.length})</h3>
            {#if edgeLoading}
              <p class="muted">Loading referenced symbols…</p>
            {:else if edgeError}
              <div class="notice-banner">{edgeError}</div>
            {:else if topSymbols.length === 0}
              <p class="faint">
                No direct cross-module symbol references recorded (build or runtime dependency).
              </p>
            {:else}
              <ul class="dep-list">
                {#each topSymbols as sym}
                  <li>
                    <a href={symbolHref(sym.symbolId)} class="mono" style="word-break: break-word;">{sym.name}</a>
                    <span class="dep-tags">
                      <span class="badge badge-neutral">{sym.kind}</span>
                      <span class="faint">({sym.count.toLocaleString()})</span>
                    </span>
                  </li>
                {/each}
              </ul>
            {/if}
          </div>
        {:else}
          <p class="muted">
            Select any module or dependency edge in the graph to inspect its purpose, size, retail image base, and dependencies. Double-click a module node or pick one from the table below to drill into its subsystems and classes.
          </p>
          <p class="faint" style="margin-top: 1rem;">
            Snapshot commit <code class="mono">{overview.gitCommit}</code> · schema v{overview.schemaVersion} · generated {overview.generatedAt}.
          </p>
        {/if}
      </div>
    </aside>
  </section>

  <section class="card modules-panel">
    <div class="card-header">
      <h2>All Modules ({filteredModules.length})</h2>
      <input
        type="search"
        class="input compact"
        placeholder="Filter modules..."
        bind:value={tableFilter}
        aria-label="Filter modules table"
      />
    </div>
    <div style="overflow-x: auto;">
      <table class="data-table">
        <thead>
          <tr>
            <th>Module</th>
            <th>Area</th>
            <th>Kind</th>
            <th>Retail Base</th>
            <th>Files</th>
            <th>Lines</th>
            <th>Symbols</th>
            <th>Purpose</th>
          </tr>
        </thead>
        <tbody>
          {#each filteredModules as m}
            <tr>
              <td class="mono"><a href={moduleHref(m.name)}><strong>{m.name}</strong></a></td>
              <td>{overview.groups[m.group]?.label ?? m.group}</td>
              <td>
                <span class="badge {badgeClass(m)}">{m.kind}</span>
                {#if m.isThirdParty}<span class="badge badge-tp">3p</span>{/if}
              </td>
              <td class="mono faint">{m.retailImageBase ?? '—'}</td>
              <td>{m.fileCount}</td>
              <td>{m.lineCount.toLocaleString()}</td>
              <td>{m.symbolCount.toLocaleString()}</td>
              <td class="muted">{m.summary}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    </div>
  </section>
</div>

<style>
  .overview-page {
    display: flex;
    flex-direction: column;
    gap: 2rem;
  }
  .hero {
    display: flex;
    flex-direction: column;
    gap: 1.75rem;
    padding-top: 0.5rem;
  }
  .hero-main {
    min-width: 0;
    display: flex;
    flex-direction: column;
    gap: 1rem;
  }
  .hero-brand {
    display: flex;
    align-items: center;
    gap: 14px;
  }
  h1 {
    margin: 0;
    font-size: var(--fs-hero);
    line-height: var(--lh-tight);
    letter-spacing: var(--ls-heading);
    text-transform: uppercase;
  }
  .hero-lead {
    margin: 0;
    max-width: 640px;
    color: var(--text-lead);
    font-size: var(--fs-lead);
  }
  .hero-actions {
    display: flex;
    flex-wrap: wrap;
    gap: 12px;
    margin-top: 4px;
  }
  .stat-grid {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(170px, 1fr));
    gap: 12px;
  }
  .stat {
    display: flex;
    flex-direction: column;
    padding: 16px 18px;
    min-width: 0;
  }
  .stat-val {
    font-family: var(--font-display);
    font-weight: 700;
    font-size: var(--fs-stat);
    line-height: 1;
    color: var(--text-heading);
    font-variant-numeric: tabular-nums;
    white-space: nowrap;
  }
  .stat-lbl {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-label);
    letter-spacing: var(--ls-label);
    color: var(--text-muted);
    text-transform: uppercase;
    margin-top: 6px;
  }
  @media (max-width: 640px) {
    h1 {
      font-size: var(--fs-title);
    }
    .stat-val {
      font-size: var(--fs-h2);
    }
  }
  .process-panel {
    padding: 1rem 1.5rem;
  }
  .process-row {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.6rem 1.25rem;
  }
  .process-label {
    flex: 0 0 auto;
    color: var(--amber);
  }
  .process-bar {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
  }
  .proc-desc {
    margin-top: 0.85rem;
    padding-top: 0.75rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
    color: var(--text-lead);
  }
  .proc-desc strong {
    color: var(--text-heading);
  }
  .proc-counts {
    font-size: var(--fs-sm);
    margin-top: 0.2rem;
  }
  .graph-layout {
    display: grid;
    grid-template-columns: minmax(0, 1fr) 360px;
    gap: 1.5rem;
    align-items: start;
  }
  @media (max-width: 1080px) {
    .graph-layout {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .toolbar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.75rem 1rem;
    font-size: var(--fs-body);
  }
  .toggle {
    display: inline-flex;
    align-items: center;
    gap: 0.4rem;
    min-height: 32px;
    cursor: pointer;
    color: var(--text-muted);
  }
  .compact {
    min-height: 34px;
    font-size: var(--fs-sm);
  }
  .legend {
    display: flex;
    flex-wrap: wrap;
    gap: 0.5rem 1.1rem;
    padding: 0.7rem 1.5rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-sm);
    color: var(--text-muted);
  }
  .swatch {
    display: inline-block;
    width: 11px;
    height: 11px;
    margin-right: 5px;
    vertical-align: middle;
    border: 2px solid;
  }
  .sw-exe { border-color: var(--graph-exe); background: var(--graph-exe-bg); }
  .sw-dll { border-color: var(--graph-dll); background: var(--graph-node); }
  .sw-tp { border-color: var(--graph-lib); background: var(--graph-lib-bg); border-style: dashed; }
  .sw-res { border-color: var(--graph-res); background: var(--graph-res-bg); }
  .line-swatch {
    display: inline-block;
    width: 18px;
    height: 0;
    border-top: 2px solid var(--graph-edge);
    margin-right: 5px;
    vertical-align: middle;
  }
  .ls-rt { border-top-style: dashed; border-top-color: var(--graph-edge-runtime); }
  .ls-sym { border-top-style: dotted; border-top-color: var(--graph-edge-symbol); }
  .inspector .card-body {
    max-height: 680px;
    overflow-y: auto;
  }
  .inspector .card-header h2 {
    font-size: var(--fs-panel);
  }
  .edge-title {
    word-break: break-word;
  }
  .badge-row {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
    margin-bottom: 0.8rem;
  }
  .summary-text {
    margin: 0 0 0.9rem;
    font-size: var(--fs-body);
    color: var(--text-lead);
  }
  .kv {
    display: grid;
    grid-template-columns: 74px minmax(0, 1fr);
    gap: 0.45rem 0.75rem;
    margin: 0 0 1rem;
    font-size: var(--fs-sm);
  }
  .kv dt {
    color: var(--text-muted);
  }
  .kv dd {
    margin: 0;
    word-break: break-word;
  }
  .dep-section {
    margin-top: 1rem;
    padding-top: 0.85rem;
    border-top: 1px solid var(--border-soft);
  }
  .dep-section h3 {
    margin: 0 0 0.55rem;
    font-size: var(--fs-label);
    font-weight: 600;
    color: var(--text-muted);
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
  }
  .dep-list {
    list-style: none;
    padding: 0;
    margin: 0;
    display: flex;
    flex-direction: column;
    gap: 0.4rem;
  }
  .dep-list li {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 0.3rem;
    font-size: var(--fs-sm);
  }
  .dep-tags {
    display: inline-flex;
    flex-wrap: wrap;
    gap: 0.3rem;
    align-items: center;
  }
</style>
