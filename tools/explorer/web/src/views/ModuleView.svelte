<script lang="ts">
  import { loadModuleDetail } from '../lib/data';
  import { fileHref, moduleHref, subsystemHref, symbolHref } from '../lib/router';
  import type { ModuleDetail } from '../lib/types';

  let { moduleName }: { moduleName: string } = $props();

  let detail = $state<ModuleDetail | null>(null);
  let error = $state<string | null>(null);
  let symFilter = $state('');
  let symKindFilter = $state('all');

  $effect(() => {
    detail = null;
    error = null;
    loadModuleDetail(moduleName)
      .then((d) => { detail = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  let filteredSymbols = $derived.by(() => {
    if (!detail) return [];
    const q = symFilter.trim().toLowerCase();
    return detail.symbols
      .filter((s) => symKindFilter === 'all' || s.kind === symKindFilter)
      .filter((s) => !q || s.name.toLowerCase().includes(q) || s.file.toLowerCase().includes(q))
      .slice(0, 200);
  });
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>{moduleName}</span>
</div>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !detail}
  <p class="muted">Loading module {moduleName}…</p>
{:else}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-body">
      <div class="mod-head">
        <div>
          <span class="eyebrow amber">Module</span>
          <h1 class="mod-title">{detail.name}</h1>
          <p class="mod-summary">{detail.summary}</p>
        </div>
        <div class="badges">
          <span class="badge badge-{detail.kind}">{detail.kind.toUpperCase()}</span>
          {#if detail.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
          {#if detail.isResource}<span class="badge badge-res">resource-only</span>{/if}
          {#if detail.retail}
            <span class="badge badge-neutral mono">
              {detail.retail.retailBinary} ({detail.retail.imageBaseHex}..{detail.retail.endHex})
            </span>
          {/if}
        </div>
      </div>
      <div class="meta-line faint mono">
        Project: {detail.projectFile} · {detail.fileCount} files · {detail.lineCount.toLocaleString()} lines · {detail.tuCount} TUs · {detail.symbolCount.toLocaleString()} symbols
      </div>
    </div>
  </section>

  <div class="two-col">
    <section class="card">
      <div class="card-header">
        <h2>Subsystems ({detail.subsystems.length})</h2>
      </div>
      <div style="overflow-x: auto; max-height: 460px; overflow-y: auto;">
        {#if detail.subsystems.length === 0}
          <p class="muted" style="padding: 1rem 1.5rem;">No C/C++ source folders in this module.</p>
        {:else}
          <table class="data-table">
            <thead>
              <tr>
                <th>Folder</th>
                <th>Files</th>
                <th>Lines</th>
              </tr>
            </thead>
            <tbody>
              {#each detail.subsystems as sub}
                <tr>
                  <td class="mono" style="padding-left: {1.5 + (sub.path ? sub.path.split('/').length * 0.85 : 0)}rem">
                    <a href={subsystemHref(detail.name, sub.path)}>
                      {sub.path || '(module root)'}
                    </a>
                  </td>
                  <td>{sub.fileCount}</td>
                  <td>{sub.lineCount.toLocaleString()}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        {/if}
      </div>
    </section>

    <section class="card">
      <div class="card-header">
        <h2>Most Referenced Classes & Types</h2>
      </div>
      <div style="overflow-x: auto; max-height: 460px; overflow-y: auto;">
        {#if detail.topClasses.length === 0}
          <p class="muted" style="padding: 1rem 1.5rem;">No indexed classes in this module.</p>
        {:else}
          <table class="data-table">
            <thead>
              <tr>
                <th>Type</th>
                <th>Kind</th>
                <th>Refs</th>
                <th>Derived</th>
                <th>Methods</th>
              </tr>
            </thead>
            <tbody>
              {#each detail.topClasses as cls}
                <tr>
                  <td class="mono"><a href={symbolHref(cls.symbolId)}>{cls.name}</a></td>
                  <td><span class="badge badge-neutral">{cls.kind}</span></td>
                  <td>{cls.refCount.toLocaleString()}</td>
                  <td>{cls.derivedCount ?? 0}</td>
                  <td>{cls.methodCount ?? 0}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        {/if}
      </div>
    </section>
  </div>

  <div class="two-col" style="margin-top: 1.5rem;">
    <section class="card">
      <div class="card-header">
        <h2>Outgoing Dependencies ({detail.outgoingDeps.length})</h2>
      </div>
      <div class="card-body">
        {#if detail.outgoingDeps.length === 0}
          <p class="muted">No outgoing dependencies.</p>
        {:else}
          {#each detail.outgoingDeps as dep}
            <details class="dep-card">
              <summary>
                <a href={moduleHref(dep.target ?? '')} class="mono"><strong>{dep.target}</strong></a>
                <span class="dep-badges">
                  {#each dep.kinds as k}
                    <span class="badge badge-neutral">{k}</span>
                  {/each}
                  {#if dep.symbolRefCount > 0}
                    <span class="faint">{dep.symbolRefCount.toLocaleString()} symbol refs</span>
                  {/if}
                </span>
              </summary>
              {#if dep.topSymbols.length > 0}
                <div class="dep-syms">
                  {#each dep.topSymbols as s}
                    <a class="badge badge-neutral mono" href={symbolHref(s.symbolId)}>
                      {s.name} ({s.count})
                    </a>
                  {/each}
                </div>
              {:else}
                <p class="faint" style="margin: 0.4rem 0 0; font-size: var(--fs-sm);">No direct cross-module symbol references recorded (build/runtime dependency).</p>
              {/if}
            </details>
          {/each}
        {/if}
      </div>
    </section>

    <section class="card">
      <div class="card-header">
        <h2>Incoming Dependents ({detail.incomingDeps.length})</h2>
      </div>
      <div class="card-body">
        {#if detail.incomingDeps.length === 0}
          <p class="muted">No other modules depend on {detail.name}.</p>
        {:else}
          {#each detail.incomingDeps as dep}
            <details class="dep-card">
              <summary>
                <a href={moduleHref(dep.source ?? '')} class="mono"><strong>{dep.source}</strong></a>
                <span class="dep-badges">
                  {#each dep.kinds as k}
                    <span class="badge badge-neutral">{k}</span>
                  {/each}
                  {#if dep.symbolRefCount > 0}
                    <span class="faint">{dep.symbolRefCount.toLocaleString()} symbol refs</span>
                  {/if}
                </span>
              </summary>
              {#if dep.topSymbols.length > 0}
                <div class="dep-syms">
                  {#each dep.topSymbols as s}
                    <a class="badge badge-neutral mono" href={symbolHref(s.symbolId)}>
                      {s.name} ({s.count})
                    </a>
                  {/each}
                </div>
              {:else}
                <p class="faint" style="margin: 0.4rem 0 0; font-size: var(--fs-sm);">Build or runtime dependency.</p>
              {/if}
            </details>
          {/each}
        {/if}
      </div>
    </section>
  </div>

  <section class="card" style="margin-top: 1.5rem;">
    <div class="card-header">
      <h2>Top-Level Symbols ({detail.symbols.length.toLocaleString()})</h2>
      <div style="display: flex; gap: 0.5rem; flex-wrap: wrap;">
        <select class="input" bind:value={symKindFilter} aria-label="Filter symbol kind">
          <option value="all">All kinds</option>
          <option value="class">class</option>
          <option value="struct">struct</option>
          <option value="enum">enum</option>
          <option value="function">function</option>
          <option value="var">global var</option>
          <option value="typedef">typedef</option>
        </select>
        <input class="input" type="search" placeholder="Filter symbols..." bind:value={symFilter} />
      </div>
    </div>
    <div style="overflow-x: auto;">
      <table class="data-table">
        <thead>
          <tr>
            <th>Symbol</th>
            <th>Kind</th>
            <th>Declared in</th>
            <th>Retail</th>
            <th>Refs</th>
          </tr>
        </thead>
        <tbody>
          {#each filteredSymbols as s}
            <tr>
              <td class="mono"><a href={symbolHref(s.symbolId)}>{s.name}</a></td>
              <td><span class="badge badge-neutral">{s.kind}</span></td>
              <td class="mono"><a href={fileHref(s.file, s.line)}>{s.file}:{s.line}</a></td>
              <td class="mono faint">{s.retailAddress ?? '—'}</td>
              <td>{s.refCount}</td>
            </tr>
          {/each}
        </tbody>
      </table>
      {#if detail.symbols.length > 200 && !symFilter}
        <p class="faint" style="padding: 0.6rem 1rem; margin: 0;">Showing top 200 symbols by reference count. Use the filter box above to narrow results.</p>
      {/if}
    </div>
  </section>
{/if}

<style>
  .mod-head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 1rem;
    flex-wrap: wrap;
  }
  .mod-title {
    margin: 0.35rem 0 0.4rem;
    font-size: var(--fs-title);
    line-height: var(--lh-tight);
  }
  .mod-summary {
    margin: 0;
    max-width: 760px;
    color: var(--text-lead);
    font-size: var(--fs-lead);
  }
  .badges {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
  }
  .meta-line {
    margin-top: 0.9rem;
    padding-top: 0.75rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-sm);
  }
  .two-col {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 1.5rem;
  }
  @media (max-width: 960px) {
    .two-col {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .dep-card {
    border: 1px solid var(--border-soft);
    background: var(--bg-muted);
    padding: 0.55rem 0.8rem;
    margin-bottom: 0.5rem;
  }
  .dep-card[open] {
    border-color: var(--border-strong);
  }
  .dep-card summary {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 0.5rem;
    flex-wrap: wrap;
    min-height: 28px;
  }
  .dep-badges {
    display: inline-flex;
    flex-wrap: wrap;
    gap: 0.3rem;
    align-items: center;
    font-size: var(--fs-sm);
  }
  .dep-syms {
    display: flex;
    flex-wrap: wrap;
    gap: 0.35rem;
    margin-top: 0.6rem;
    padding-top: 0.55rem;
    border-top: 1px solid var(--border-soft);
  }
</style>
