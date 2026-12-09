<script lang="ts">
  import { tick, untrack } from 'svelte';
  import { loadFileDetail } from '../lib/data';
  import { highlightCppLines, type CodeSpan } from '../lib/highlight';
  import { fileHref, moduleHref, subsystemHref, symbolHref } from '../lib/router';
  import type { FileDetail } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    filePath,
    highlightLine,
    highlightEndLine,
    theme,
  }: {
    filePath: string;
    highlightLine?: number;
    highlightEndLine?: number;
    theme: Theme;
  } = $props();

  let detail = $state<FileDetail | null>(null);
  let highlightedLines = $state<string[]>([]);
  let error = $state<string | null>(null);
  let activeLine = $state<number | undefined>(undefined);
  let activeEndLine = $state<number | undefined>(undefined);
  let outlineFilter = $state('');

  $effect(() => {
    activeLine = highlightLine;
    activeEndLine = highlightEndLine;
  });

  $effect(() => {
    const targetPath = filePath;
    detail = null;
    highlightedLines = [];
    error = null;
    let cancelled = false;
    loadFileDetail(targetPath)
      .then((d) => {
        if (!cancelled) detail = d;
      })
      .catch((e) => {
        if (!cancelled) error = e instanceof Error ? e.message : String(e);
      });
    return () => {
      cancelled = true;
    };
  });

  $effect(() => {
    const d = detail;
    const t = theme;
    if (!d) return;
    let cancelled = false;
    const spansMap = new Map<number, CodeSpan[]>();
    for (const [ln, col, len, sid] of d.spans) {
      let arr = spansMap.get(ln);
      if (!arr) {
        arr = [];
        spansMap.set(ln, arr);
      }
      arr.push({ col, len, symbolId: sid });
    }
    highlightCppLines(d.content, t, spansMap, 1).then(async (lines) => {
      if (cancelled) return;
      highlightedLines = lines;
      const targetLine = untrack(() => activeLine);
      if (targetLine) {
        await tick();
        if (cancelled) return;
        const el = document.getElementById(`L${targetLine}`);
        el?.scrollIntoView({ behavior: 'smooth', block: 'center' });
      }
    });
    return () => {
      cancelled = true;
    };
  });

  $effect(() => {
    const targetLine = activeLine;
    if (targetLine && highlightedLines.length > 0) {
      tick().then(() => {
        const el = document.getElementById(`L${targetLine}`);
        el?.scrollIntoView({ behavior: 'smooth', block: 'center' });
      });
    }
  });

  let filteredOutline = $derived.by(() => {
    if (!detail) return [];
    const q = outlineFilter.trim().toLowerCase();
    if (!q) return detail.outline;
    return detail.outline.filter((o) => o.name.toLowerCase().includes(q) || o.kind.toLowerCase().includes(q));
  });

  function jumpToLine(line: number) {
    activeLine = line;
    activeEndLine = undefined;
    window.location.hash = fileHref(filePath, line);
    tick().then(() => {
      const el = document.getElementById(`L${line}`);
      el?.scrollIntoView({ behavior: 'smooth', block: 'center' });
    });
  }
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  {#if detail}
    <span class="sep">/</span>
    <a href={moduleHref(detail.module)}>{detail.module}</a>
    {#if detail.subsystem}
      <span class="sep">/</span>
      <a href={subsystemHref(detail.module, detail.subsystem)}>{detail.subsystem}</a>
    {/if}
  {/if}
  <span class="sep">/</span>
  <span class="mono">{filePath.split('/').pop()}</span>
</div>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !detail}
  <p class="muted">Loading {filePath}…</p>
{:else}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-body">
      <div class="file-head">
        <div>
          <h1 class="mono" style="margin: 0 0 0.35rem; word-break: break-word;">{detail.path}</h1>
          <div class="muted">
            Module <a href={moduleHref(detail.module)} class="mono">{detail.module}</a>
            · {detail.lines.toLocaleString()} lines
            · {detail.outline.length} symbols in outline
            · {detail.spans.length.toLocaleString()} clickable symbol references
          </div>
        </div>
        <div style="display: flex; gap: 0.35rem; flex-wrap: wrap;">
          <span class="badge badge-neutral">{detail.isHeader ? 'header' : 'source'}</span>
          {#if detail.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
          {#if detail.retailOrigin}
            <span class="badge badge-exe mono">Retail origin: {detail.retailOrigin}</span>
          {/if}
        </div>
      </div>

      {#if detail.docComment}
        <div class="doc-block">{detail.docComment}</div>
      {/if}

      <div class="inc-grid">
        <details>
          <summary>Includes ({detail.includes.length})</summary>
          {#if detail.includes.length === 0}
            <p class="faint">No resolved src/ includes.</p>
          {:else}
            <ul class="inc-list">
              {#each detail.includes as inc}
                <li class="mono"><a href={fileHref(inc)}>{inc}</a></li>
              {/each}
            </ul>
          {/if}
        </details>

        <details>
          <summary>Included by ({detail.includedBy.length})</summary>
          {#if detail.includedBy.length === 0}
            <p class="faint">Not included by any other parsed src/ file.</p>
          {:else}
            <ul class="inc-list">
              {#each detail.includedBy.slice(0, 120) as inc}
                <li class="mono"><a href={fileHref(inc)}>{inc}</a></li>
              {/each}
              {#if detail.includedBy.length > 120}
                <li class="faint">… and {detail.includedBy.length - 120} more files</li>
              {/if}
            </ul>
          {/if}
        </details>
      </div>
    </div>
  </section>

  <div class="file-layout">
    <aside class="card outline-card">
      <div class="card-header">
        <h2>Outline ({detail.outline.length})</h2>
      </div>
      <div class="outline-search">
        <input class="input" style="width:100%;" type="search" placeholder="Filter outline..." bind:value={outlineFilter} />
      </div>
      <div class="outline-body">
        {#if filteredOutline.length === 0}
          <p class="faint" style="padding: 0.75rem;">No symbols in outline.</p>
        {:else}
          {#each filteredOutline as item}
            <div class="outline-row">
              <button class="line-jump mono faint" onclick={() => jumpToLine(item.line)} title="Jump to line {item.line}">
                :{item.line}
              </button>
              <span class="badge badge-neutral">{item.kind}</span>
              <a href={symbolHref(item.symbolId)} class="mono out-name" title={item.name}>
                {item.shortName}
              </a>
            </div>
          {/each}
        {/if}
      </div>
    </aside>

    <section class="card code-card">
      <div class="card-header">
        <span class="code-hint">Source — click any underlined identifier to open its symbol page</span>
        {#if activeLine}
          <span class="badge badge-neutral mono">
            {#if activeEndLine && activeEndLine > activeLine}
              Lines {activeLine}–{activeEndLine}
            {:else}
              Line {activeLine}
            {/if}
          </span>
        {/if}
      </div>
      <div class="code-scroll">
        {#if highlightedLines.length === 0}
          <p class="muted" style="padding: 1rem 1.5rem;">Highlighting source…</p>
        {:else}
          <table class="code-table">
            <tbody>
              {#each highlightedLines as html, idx}
                {@const ln = idx + 1}
                {@const isHighlighted = Boolean(activeLine && ln >= activeLine && ln <= (activeEndLine ?? activeLine))}
                <tr id="L{ln}" class:highlighted={isHighlighted}>
                  <td class="ln">
                    <a href={fileHref(detail.path, ln)} onclick={(e) => { e.preventDefault(); jumpToLine(ln); }}>{ln}</a>
                  </td>
                  <td class="code-line">{@html html || ' '}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        {/if}
      </div>
    </section>
  </div>
{/if}

<style>
  .file-head {
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 1rem;
    flex-wrap: wrap;
  }
  .doc-block {
    margin-top: 1rem;
  }
  .inc-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 0.75rem 1.5rem;
    margin-top: 1rem;
    padding-top: 0.9rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
  }
  @media (max-width: 800px) {
    .inc-grid {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .inc-grid summary {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-btn);
    letter-spacing: var(--ls-display);
    text-transform: uppercase;
    color: var(--text-muted);
    min-height: 28px;
  }
  .inc-grid summary:hover {
    color: var(--text-heading);
  }
  .inc-list {
    list-style: none;
    padding: 0;
    margin: 0.4rem 0 0;
    max-height: 180px;
    overflow-y: auto;
    font-size: var(--fs-sm);
  }
  .inc-list li {
    padding: 0.12rem 0;
  }
  .file-layout {
    display: grid;
    grid-template-columns: 300px minmax(0, 1fr);
    gap: 1.5rem;
    align-items: start;
  }
  @media (max-width: 1020px) {
    .file-layout {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .outline-card {
    position: sticky;
    top: 76px;
    max-height: calc(100vh - 96px);
    display: flex;
    flex-direction: column;
  }
  @media (max-width: 1020px) {
    .outline-card {
      position: relative;
      top: auto;
      max-height: 420px;
    }
  }
  .outline-search {
    padding: 0.6rem 0.9rem;
    border-bottom: 1px solid var(--border-soft);
  }
  .outline-body {
    overflow-y: auto;
    padding: 0.4rem 0.5rem;
  }
  .outline-row {
    display: flex;
    align-items: center;
    gap: 0.4rem;
    padding: 0.22rem 0.3rem;
    font-size: var(--fs-sm);
  }
  .outline-row:hover {
    background: var(--bg-hover);
  }
  .outline-row .badge {
    font-size: var(--fs-2xs);
    padding: 1px 6px;
  }
  .line-jump {
    background: none;
    border: none;
    padding: 0;
    cursor: pointer;
    font-size: var(--fs-xs);
    min-width: 40px;
    min-height: 22px;
    text-align: right;
  }
  .line-jump:hover {
    color: var(--accent-text);
  }
  .out-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .code-hint {
    font-size: var(--fs-sm);
    color: var(--text-muted);
  }
  .code-scroll {
    overflow-x: auto;
  }
  .ln a {
    color: inherit;
  }
</style>
