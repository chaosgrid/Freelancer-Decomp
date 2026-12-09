<script lang="ts">
  import { loadIniIndex, loadRetailIndex } from '../lib/data';
  import { fileHref, moduleHref, navigate, symbolHref } from '../lib/router';
  import { isRetailAddressQuery, searchEngine } from '../lib/search';
  import type { IniIndex, IniKeyItem, RetailIndex, RetailMatchResult, SearchItem } from '../lib/types';

  let {
    initialQuery,
    initialTab,
    initialIniId,
  }: {
    initialQuery: string;
    initialTab?: string;
    initialIniId?: string;
  } = $props();

  let query = $state('');
  let tab = $state<string>('all');
  let selectedIniId = $state<string | null>(null);
  let textResults = $state<SearchItem[]>([]);
  let retailResults = $state<RetailMatchResult[]>([]);
  let iniIndex = $state<IniIndex | null>(null);
  let retailIndex = $state<RetailIndex | null>(null);
  let membersReady = $state(false);
  let loading = $state(true);

  $effect(() => {
    query = initialQuery;
    tab = initialTab || 'all';
    selectedIniId = initialIniId || null;
  });

  async function initIndices() {
    loading = true;
    await searchEngine.ensureCore();
    retailIndex = searchEngine.getRetailIndex() ?? (await loadRetailIndex());
    loading = false;
    runSearch();
    // Load member shard & full INI index lazily
    searchEngine.ensureMembers().then(() => {
      membersReady = true;
      runSearch();
    });
    loadIniIndex().then((idx) => {
      iniIndex = idx;
    });
  }

  $effect(() => {
    void initialQuery;
    void initialTab;
    initIndices();
  });

  function runSearch() {
    const q = query.trim();
    if (!q) {
      textResults = [];
      retailResults = [];
      return;
    }
    retailResults = isRetailAddressQuery(q) ? searchEngine.searchRetail(q) : [];
    textResults = searchEngine.searchText(q, 120, tab === 'retail' ? 'all' : tab);
  }

  function onQueryChange() {
    selectedIniId = null;
    runSearch();
    navigate({ view: 'search', query, tab });
  }

  let selectedIniItem = $derived<IniKeyItem | null>(
    iniIndex && selectedIniId
      ? (iniIndex.items.find((i) => i.id === selectedIniId) ?? null)
      : null
  );

  let iniBrowseItems = $derived.by(() => {
    if (!iniIndex) return [];
    const q = query.trim().toLowerCase();
    return iniIndex.items
      .filter((i) => !q || i.name.toLowerCase().includes(q) || i.sections.some((s) => s.toLowerCase().includes(q)))
      .slice(0, 120);
  });

  function itemHref(item: SearchItem): string {
    if (item.kind === 'module') return moduleHref(item.target);
    if (item.kind === 'file') return fileHref(item.target);
    if (item.kind === 'ini_key' || item.kind === 'ini_section') {
      return `#/search?q=${encodeURIComponent(item.name)}&tab=ini&ini=${encodeURIComponent(item.target)}`;
    }
    return symbolHref(item.target);
  }
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>Search, INI Keys & Retail Addresses</span>
</div>

<section class="card" style="margin-bottom: 1.5rem;">
  <div class="card-body">
    <span class="eyebrow amber">Search</span>
    <h1 class="page-title">Search Codebase, INI Data Keys & Retail Addresses</h1>
    <div class="search-row">
      <input
        class="input search-big"
        type="search"
        bind:value={query}
        oninput={runSearch}
        onchange={onQueryChange}
        placeholder="e.g. CShip::SetTarget, distance_render, 0x06295c40, Common+0x35c40, Ship.cpp..."
        aria-label="Search query"
      />
      <div class="tabs">
        {#each [['all', 'All'], ['symbols', 'Symbols'], ['files', 'Files & Modules'], ['ini', 'INI Keys'], ['retail', 'Retail Addresses']] as [id, lbl]}
          <button
            class="btn"
            class:active={tab === id}
            onclick={() => { tab = id; runSearch(); navigate({ view: 'search', query, tab }); }}
          >
            {lbl}
          </button>
        {/each}
      </div>
    </div>
    <p class="faint" style="margin: 0.75rem 0 0; font-size: var(--fs-sm);">
      Retail lookup accepts an absolute virtual address (<code class="mono">0x06295c40</code>) or <code class="mono">module+offset</code> (<code class="mono">Common+35c40</code>, <code class="mono">rp8+0x1234</code>).
      {#if !membersReady} Loading method & field index…{/if}
    </p>
  </div>
</section>

{#if retailResults.length > 0 || tab === 'retail'}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-header">
      <h2>Retail Address Lookup</h2>
      {#if retailIndex}
        <span class="faint" style="font-size: var(--fs-sm);">
          {retailIndex.totalFunctionsTagged.toLocaleString()} functions currently carry <code>// Retail: 0x...</code> tags
        </span>
      {/if}
    </div>
    <div class="card-body">
      <div class="notice-banner" style="margin-bottom: 0.75rem;">
        Matches are resolved by the <strong>nearest function start at or below the query address</strong> within the same module. Only definitions annotated with <code>// Retail: 0x...</code> are indexed.
      </div>
      {#if retailResults.length > 0}
        <table class="data-table">
          <thead>
            <tr><th>Module</th><th>Query VA</th><th>Offset</th><th>Nearest Function Start</th><th>Delta</th><th>Source</th></tr>
          </thead>
          <tbody>
            {#each retailResults as r}
              <tr>
                <td class="mono"><a href={moduleHref(r.module)}>{r.module}</a> <span class="faint">({r.retailBinary})</span></td>
                <td class="mono">{r.queryAddress}</td>
                <td class="mono">+{r.offset}</td>
                {#if r.match}
                  <td class="mono">
                    <a href={symbolHref(r.match.symbolId)}><strong>{r.match.name}</strong></a>
                    <span class="faint">({r.match.hex})</span>
                  </td>
                  <td class="mono">+0x{(r.delta ?? 0).toString(16)}</td>
                  <td class="mono"><a href={fileHref(r.match.file, r.match.line)}>{r.match.file}:{r.match.line}</a></td>
                {:else}
                  <td colspan="3" class="muted">No function tagged with <code>// Retail:</code> at or below {r.queryAddress} in {r.module}.</td>
                {/if}
              </tr>
            {/each}
          </tbody>
        </table>
      {:else if tab === 'retail' && retailIndex}
        <p class="muted" style="margin-top: 0;">Enter an address above (for example <code class="mono">0x06295c40</code> or <code class="mono">Common+0x35c40</code>), or inspect retail module base ranges below:</p>
        <div style="overflow-x: auto;">
          <table class="data-table">
            <thead>
              <tr><th>Module</th><th>Retail Binary</th><th>ImageBase</th><th>End</th><th>Tagged Functions</th></tr>
            </thead>
            <tbody>
              {#each Object.entries(retailIndex.bases) as [mod, info]}
                <tr>
                  <td class="mono"><a href={moduleHref(mod)}>{mod}</a></td>
                  <td class="mono">{info.retailBinary}</td>
                  <td class="mono">{info.imageBaseHex}</td>
                  <td class="mono">{info.endHex}{#if info.endEstimated} <span class="faint">(est.)</span>{/if}</td>
                  <td>{(retailIndex.byModule[mod] || []).length}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {/if}
    </div>
  </section>
{/if}

{#if selectedIniItem}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-header">
      <h2 class="mono">INI {selectedIniItem.kind === 'section' ? 'Section' : 'Key'}: {selectedIniItem.name}</h2>
      <span class="badge badge-tp">Extracted (not curated)</span>
    </div>
    <div class="card-body">
      {#if iniIndex}
        <p class="faint" style="margin: 0 0 0.75rem; font-size: var(--fs-sm);">{iniIndex.disclaimer}</p>
      {/if}
      <table class="data-table">
        <thead>
          <tr><th>Section</th><th>Parser</th><th>Reader Function</th><th>Target Member (inferred)</th><th>Location</th></tr>
        </thead>
        <tbody>
          {#each selectedIniItem.occurrences as occ}
            <tr>
              <td class="mono">
                {#if occ.section}
                  [{occ.section}]{#if occ.sectionInferred} <span class="faint">(inferred)</span>{/if}
                {:else}
                  —
                {/if}
              </td>
              <td><span class="badge badge-neutral">{occ.parser}</span></td>
              <td class="mono">
                {#if occ.functionId && occ.functionName}
                  <a href={symbolHref(occ.functionId)}>{occ.functionName}</a>
                {:else}
                  <span class="faint">—</span>
                {/if}
              </td>
              <td class="mono">{occ.targetMember ?? '—'}</td>
              <td class="mono"><a href={fileHref(occ.file, occ.line)}>{occ.file}:{occ.line}</a></td>
            </tr>
          {/each}
        </tbody>
      </table>
    </div>
  </section>
{/if}

{#if tab === 'ini'}
  <section class="card">
    <div class="card-header">
      <h2>Extracted INI Sections & Keys {#if iniIndex}({iniIndex.uniqueSections} sections, {iniIndex.uniqueKeys} keys){/if}</h2>
      <span class="badge badge-tp">Extracted (not curated)</span>
    </div>
    {#if !iniIndex}
      <p class="muted" style="padding: 1rem 1.5rem;">Loading INI index…</p>
    {:else}
      <p class="faint" style="padding: 0.75rem 1.5rem 0; margin: 0; font-size: var(--fs-sm);">{iniIndex.disclaimer}</p>
      <div style="overflow-x: auto; margin-top: 0.5rem;">
        <table class="data-table">
          <thead>
            <tr><th>Kind</th><th>Name</th><th>Sections</th><th>Reader(s)</th><th>Target Member</th></tr>
          </thead>
          <tbody>
            {#each iniBrowseItems as item}
              <tr>
                <td><span class="badge badge-neutral">{item.kind}</span></td>
                <td class="mono">
                  <button
                    class="link-btn mono"
                    onclick={() => { selectedIniId = item.id; }}
                  >
                    <strong>{item.name}</strong>
                  </button>
                </td>
                <td class="mono muted">{item.sections.slice(0, 3).map((s) => `[${s}]`).join(', ') || '—'}</td>
                <td class="mono">
                  {#if item.occurrences[0]?.functionId}
                    <a href={symbolHref(item.occurrences[0].functionId)}>{item.occurrences[0].functionName}</a>
                    {#if item.occurrences.length > 1}
                      <span class="faint"> (+{item.occurrences.length - 1})</span>
                    {/if}
                  {:else if item.occurrences[0]}
                    <a href={fileHref(item.occurrences[0].file, item.occurrences[0].line)}>{item.occurrences[0].file}:{item.occurrences[0].line}</a>
                  {:else}
                    <span class="faint">—</span>
                  {/if}
                </td>
                <td class="mono faint">{item.occurrences.find((o) => o.targetMember)?.targetMember ?? '—'}</td>
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    {/if}
  </section>
{:else if tab !== 'retail'}
  <section class="card">
    <div class="card-header">
      <h2>Results ({textResults.length})</h2>
    </div>
    {#if loading}
      <p class="muted" style="padding: 1rem 1.5rem;">Loading search index…</p>
    {:else if !query.trim()}
      <p class="muted" style="padding: 1rem 1.5rem;">
        Type a class name, function name, file path, INI key (for example <code class="mono">distance_render</code> or <code class="mono">thrust_force</code>), or a retail address (<code class="mono">0x06295c40</code>, <code class="mono">Common+35c40</code>).
      </p>
    {:else if textResults.length === 0}
      <p class="muted" style="padding: 1rem 1.5rem;">No matches for "{query}".</p>
    {:else}
      <div style="overflow-x: auto;">
        <table class="data-table">
          <thead>
            <tr><th>Kind</th><th>Name</th><th>Module</th><th>Location / Context</th></tr>
          </thead>
          <tbody>
            {#each textResults as item}
              <tr>
                <td><span class="badge badge-neutral">{item.kind}</span></td>
                <td class="mono">
                  <a href={itemHref(item)}>{item.name}</a>
                  {#if item.retail}<span class="badge badge-exe mono" style="margin-left: 0.4rem;">{item.retail}</span>{/if}
                </td>
                <td class="mono"><a href={moduleHref(item.module)}>{item.module}</a></td>
                <td class="mono muted">{item.sub}</td>
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    {/if}
  </section>
{/if}

<style>
  .page-title {
    margin: 0.35rem 0 1rem;
    font-size: var(--fs-title);
  }
  .search-row {
    display: flex;
    flex-direction: column;
    gap: 0.75rem;
  }
  .search-big {
    width: 100%;
    min-height: 46px;
    font-size: var(--fs-body);
    padding: 0 14px;
  }
  .tabs {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
  }
  .link-btn {
    background: none;
    border: none;
    padding: 0;
    color: var(--accent-text);
    cursor: pointer;
    text-align: left;
    font-size: var(--fs-sm);
  }
  .link-btn:hover {
    color: var(--accent-strong);
    text-decoration: underline;
  }
</style>
