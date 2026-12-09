<script lang="ts">
  import HierarchyGraph from '../components/HierarchyGraph.svelte';
  import { loadFileDetail, loadSymbol } from '../lib/data';
  import { highlightCppLines, type CodeSpan } from '../lib/highlight';
  import { fileHref, guideHref, moduleHref, navigate, symbolHref } from '../lib/router';
  import type { FieldMember, MethodMember, SymbolRecord } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    symbolId,
    theme,
  }: {
    symbolId: string;
    theme: Theme;
  } = $props();

  let sym = $state<SymbolRecord | null>(null);
  let loading = $state(true);
  let notFound = $state(false);
  let error = $state<string | null>(null);
  let bodyLines = $state<string[]>([]);
  let bodyLoading = $state(false);
  let bodyError = $state<string | null>(null);

  const FUNCTION_KINDS = new Set([
    'function',
    'method',
    'ctor',
    'dtor',
    'conversion',
    'function_template',
  ]);

  $effect(() => {
    const targetId = symbolId;
    loading = true;
    notFound = false;
    error = null;
    sym = null;
    let cancelled = false;
    loadSymbol(targetId)
      .then((res) => {
        if (cancelled) return;
        if (!res) notFound = true;
        else sym = res;
      })
      .catch((e) => {
        if (!cancelled) error = e instanceof Error ? e.message : String(e);
      })
      .finally(() => {
        if (!cancelled) loading = false;
      });
    return () => {
      cancelled = true;
    };
  });

  $effect(() => {
    const currentSym = sym;
    const t = theme;
    bodyLines = [];
    bodyError = null;
    if (
      !currentSym ||
      !FUNCTION_KINDS.has(currentSym.kind) ||
      !currentSym.definition ||
      !currentSym.body ||
      currentSym.body[0] < 1 ||
      currentSym.body[1] < currentSym.body[0] ||
      currentSym.body[1] - currentSym.body[0] > 300
    ) {
      bodyLoading = false;
      return;
    }

    const [startLine, endLine] = currentSym.body;
    const defFile = currentSym.definition.file;
    bodyLoading = true;
    let cancelled = false;

    loadFileDetail(defFile)
      .then(async (file) => {
        if (cancelled) return;
        const allLines = file.content.split(/\r?\n/);
        const codeSlice = allLines.slice(startLine - 1, endLine).join('\n');
        const spansMap = new Map<number, CodeSpan[]>();
        for (const [ln, col, len, sid] of file.spans) {
          if (ln < startLine || ln > endLine) continue;
          let arr = spansMap.get(ln);
          if (!arr) {
            arr = [];
            spansMap.set(ln, arr);
          }
          arr.push({ col, len, symbolId: sid });
        }
        const lines = await highlightCppLines(codeSlice, t, spansMap, startLine);
        if (!cancelled) bodyLines = lines;
      })
      .catch((e) => {
        if (!cancelled) bodyError = e instanceof Error ? e.message : String(e);
      })
      .finally(() => {
        if (!cancelled) bodyLoading = false;
      });

    return () => {
      cancelled = true;
    };
  });

  const ACCESS_ORDER = ['public', 'protected', 'private'] as const;

  function methodsByAccess(list: MethodMember[], acc: string): MethodMember[] {
    return list.filter((m) => (m.access || 'public') === acc);
  }

  function fieldsByAccess(list: FieldMember[], acc: string): FieldMember[] {
    return list.filter((f) => (f.access || 'private') === acc);
  }

  let hasHierarchy = $derived(Boolean(sym && (sym.bases.length > 0 || sym.derived.length > 0)));
  let isRecord = $derived(
    Boolean(sym && ['class', 'struct', 'union', 'class_template'].includes(sym.kind))
  );
  let hasBodyPreview = $derived(
    Boolean(
      sym &&
        FUNCTION_KINDS.has(sym.kind) &&
        sym.definition &&
        sym.body &&
        sym.body[0] >= 1 &&
        sym.body[1] >= sym.body[0] &&
        sym.body[1] - sym.body[0] <= 300
    )
  );
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  {#if sym}
    <span class="sep">/</span>
    <a href={moduleHref(sym.module)}>{sym.module}</a>
    {#if sym.parentId}
      <span class="sep">/</span>
      <a href={symbolHref(sym.parentId)} class="mono">{sym.parentId}</a>
    {/if}
  {/if}
  <span class="sep">/</span>
  <span class="mono">{sym?.name ?? symbolId}</span>
</div>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if loading}
  <p class="muted">Loading symbol <code class="mono">{symbolId}</code>…</p>
{:else if notFound || !sym}
  <div class="card card-body">
    <h2>Symbol not found</h2>
    <p class="muted">No indexed symbol matches <code class="mono">{symbolId}</code>.</p>
    <a class="btn" href="#/search?q={encodeURIComponent(symbolId)}">Search for "{symbolId}"</a>
  </div>
{:else}
  <section class="card" style="margin-bottom: 1.5rem;">
    <div class="card-body">
      <div class="sym-head">
        <div>
          <div class="badges" style="margin-bottom: 0.75rem;">
            <span class="badge badge-dll">{sym.kind}</span>
            <a class="badge badge-neutral mono" href={moduleHref(sym.module)}>{sym.module}</a>
            {#if sym.access}<span class="badge badge-{sym.access}">{sym.access}</span>{/if}
            {#if sym.virtual}<span class="badge badge-virtual">virtual</span>{/if}
            {#if sym.pureVirtual}<span class="badge badge-pure">pure virtual</span>{/if}
            {#if sym.static}<span class="badge badge-neutral">static</span>{/if}
            {#if sym.const}<span class="badge badge-neutral">const</span>{/if}
            {#if sym.isThirdParty}<span class="badge badge-tp">third-party</span>{/if}
            {#if sym.retailAddress}
              <span class="badge badge-exe mono" title="Original binary virtual address from // Retail: annotation">
                Retail: {sym.retailAddress}
              </span>
            {/if}
          </div>
          <h1 class="mono sym-title">
            {#if sym.returnType}<span class="faint">{sym.returnType} </span>{/if}
            {sym.displayName && sym.qualifiedName.includes('::')
              ? `${sym.qualifiedName.slice(0, sym.qualifiedName.lastIndexOf('::') + 2)}${sym.displayName}`
              : (sym.displayName || sym.qualifiedName)}
          </h1>
          {#if sym.type && !sym.displayName}
            <div class="mono muted" style="margin-top: 0.25rem; font-size: var(--fs-sm);">Type: {sym.type}</div>
          {/if}
        </div>
      </div>

      {#if sym.docComment}
        <div class="doc-block">{sym.docComment}</div>
      {/if}

      <dl class="loc-grid">
        <dt>Declaration</dt>
        <dd class="mono">
          <a href={fileHref(sym.declaration.file, sym.declaration.line)}>
            {sym.declaration.file}:{sym.declaration.line}
          </a>
        </dd>
        {#if sym.definition}
          <dt>Definition</dt>
          <dd class="mono">
            <a href={fileHref(sym.definition.file, sym.definition.line)}>
              {sym.definition.file}:{sym.definition.line}
            </a>
            {#if sym.body}
              <span class="faint"> (lines {sym.body[0]}–{sym.body[1]})</span>
            {/if}
          </dd>
        {/if}
        {#if sym.size !== null}
          <dt>Size (32-bit)</dt>
          <dd class="mono">{sym.size} bytes (0x{sym.size.toString(16)})</dd>
        {/if}
        {#if sym.offset !== null}
          <dt>Field offset</dt>
          <dd class="mono">+0x{sym.offset.toString(16)} ({sym.offset} bytes)</dd>
        {/if}
        {#if sym.enumValue !== null}
          <dt>Value</dt>
          <dd class="mono">{sym.enumValue} (0x{(sym.enumValue >>> 0).toString(16)})</dd>
        {/if}
        <dt>References</dt>
        <dd>{sym.refCount.toLocaleString()} across {sym.usedBy.length} file{sym.usedBy.length === 1 ? '' : 's'}</dd>
      </dl>
    </div>
  </section>

  {#if hasBodyPreview && sym.definition && sym.body}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header">
        <div>
          <h2 style="display: inline;">Implementation</h2>
          <span class="mono faint" style="font-size: var(--fs-xs); margin-left: 0.5rem;">
            {sym.definition.file}:{sym.body[0]}–{sym.body[1]}
          </span>
        </div>
        <a class="btn" href={fileHref(sym.definition.file, sym.body[0], sym.body[1])}>Open in full file →</a>
      </div>
      {#if bodyError}
        <div class="card-body"><div class="notice-banner" style="margin-bottom: 0;">{bodyError}</div></div>
      {:else if bodyLoading && bodyLines.length === 0}
        <p class="muted" style="padding: 1rem; margin: 0;">Loading implementation…</p>
      {:else if bodyLines.length > 0}
        <div style="overflow-x: auto;">
          <table class="code-table">
            <tbody>
              {#each bodyLines as html, idx}
                {@const ln = sym.body[0] + idx}
                <tr>
                  <td class="ln"><a href={fileHref(sym.definition.file, ln)}>{ln}</a></td>
                  <td class="code-line">{@html html || ' '}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {/if}
    </section>
  {/if}

  {#if sym.guides.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Architecture Guides ({sym.guides.length})</h2></div>
      <div class="card-body guide-chips">
        {#each sym.guides as gd}
          <a class="btn active" href={guideHref(gd.slug)}>{gd.title}</a>
        {/each}
      </div>
    </section>
  {/if}

  {#if hasHierarchy}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header">
        <h2>Class Hierarchy ({sym.bases.length} base{sym.bases.length === 1 ? '' : 's'}, {sym.derived.length} derived)</h2>
      </div>
      <div class="card-body">
        <HierarchyGraph
          symbol={sym}
          {theme}
          onNavigateSymbol={(id) => navigate({ view: 'symbol', symbolId: id })}
        />
        <div class="hier-lists">
          {#if sym.bases.length > 0}
            <div>
              <h3 class="sub-h3">Base classes</h3>
              <ul class="plain-list">
                {#each sym.bases as b}
                  <li class="mono">
                    <span class="badge badge-{b.access || 'public'}">{b.access || 'public'}</span>
                    {#if b.symbolId}
                      <a href={symbolHref(b.symbolId)}>{b.name}</a>
                      <span class="faint">({b.module})</span>
                    {:else}
                      <span>{b.name}</span> <span class="faint">(external)</span>
                    {/if}
                  </li>
                {/each}
              </ul>
            </div>
          {/if}
          {#if sym.derived.length > 0}
            <div>
              <h3 class="sub-h3">Derived classes ({sym.derived.length})</h3>
              <ul class="plain-list">
                {#each sym.derived as d}
                  <li class="mono">
                    <a href={symbolHref(d.symbolId)}>{d.name}</a>
                    <span class="faint">({d.module})</span>
                  </li>
                {/each}
              </ul>
            </div>
          {/if}
        </div>
      </div>
    </section>
  {/if}

  {#if sym.overrides.length > 0 || sym.overriddenBy.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Virtual Overrides</h2></div>
      <div class="card-body hier-lists">
        {#if sym.overrides.length > 0}
          <div>
            <h3 class="sub-h3">Overrides</h3>
            <ul class="plain-list">
              {#each sym.overrides as ov}
                <li class="mono">
                  {#if ov.symbolId}
                    <a href={symbolHref(ov.symbolId)}>{ov.name}</a> <span class="faint">({ov.module})</span>
                  {:else}
                    <span>{ov.name}</span> <span class="faint">(external)</span>
                  {/if}
                </li>
              {/each}
            </ul>
          </div>
        {/if}
        {#if sym.overriddenBy.length > 0}
          <div>
            <h3 class="sub-h3">Overridden by ({sym.overriddenBy.length})</h3>
            <ul class="plain-list">
              {#each sym.overriddenBy as ov}
                <li class="mono">
                  <a href={symbolHref(ov.symbolId)}>{ov.name}</a> <span class="faint">({ov.module})</span>
                </li>
              {/each}
            </ul>
          </div>
        {/if}
      </div>
    </section>
  {/if}

  {#if isRecord}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header">
        <h2>Members ({sym.methods.length} methods · {sym.fields.length} fields{#if sym.nestedTypes.length > 0} · {sym.nestedTypes.length} nested types{/if})</h2>
      </div>
      <div class="card-body">
        {#each ACCESS_ORDER as acc}
          {@const accMethods = methodsByAccess(sym.methods, acc)}
          {@const accFields = fieldsByAccess(sym.fields, acc)}
          {#if accMethods.length > 0 || accFields.length > 0}
            <div class="access-group">
              <h3><span class="badge badge-{acc}">{acc}</span></h3>

              {#if accFields.length > 0}
                <h4 class="sub-h3">Fields ({accFields.length})</h4>
                <div style="overflow-x: auto; margin-bottom: 0.75rem;">
                  <table class="data-table">
                    <thead>
                      <tr><th>Offset</th><th>Name</th><th>Type</th></tr>
                    </thead>
                    <tbody>
                      {#each accFields as f}
                        <tr>
                          <td class="mono faint">{f.static ? 'static' : f.offset !== null ? `+0x${f.offset.toString(16)}` : '—'}</td>
                          <td class="mono">
                            <a href={symbolHref(f.symbolId)}>{f.name}</a>
                            {#if f.doc}
                              <div class="member-doc muted">{f.doc}</div>
                            {/if}
                          </td>
                          <td class="mono muted">{f.type}</td>
                        </tr>
                      {/each}
                    </tbody>
                  </table>
                </div>
              {/if}

              {#if accMethods.length > 0}
                <h4 class="sub-h3">Methods ({accMethods.length})</h4>
                <div style="overflow-x: auto;">
                  <table class="data-table">
                    <thead>
                      <tr><th>Qualifiers</th><th>Signature</th><th>Retail</th><th>Definition</th></tr>
                    </thead>
                    <tbody>
                      {#each accMethods as m}
                        <tr>
                          <td>
                            {#if m.virtual}<span class="badge badge-virtual">virtual</span>{/if}
                            {#if m.pureVirtual}<span class="badge badge-pure">=0</span>{/if}
                            {#if m.static}<span class="badge badge-neutral">static</span>{/if}
                            {#if m.const}<span class="badge badge-neutral">const</span>{/if}
                          </td>
                          <td class="mono">
                            {#if m.returnType}<span class="faint">{m.returnType} </span>{/if}
                            <a href={symbolHref(m.symbolId)}>{m.displayName}</a>
                            {#if m.doc}
                              <div class="member-doc muted">{m.doc}</div>
                            {/if}
                          </td>
                          <td class="mono faint">{m.retailAddress ?? '—'}</td>
                          <td class="mono">
                            {#if m.definition}
                              <a href={fileHref(m.definition.file, m.definition.line)}>
                                {m.definition.file.split('/').pop()}:{m.definition.line}
                              </a>
                            {:else}
                              <span class="faint">—</span>
                            {/if}
                          </td>
                        </tr>
                      {/each}
                    </tbody>
                  </table>
                </div>
              {/if}
            </div>
          {/if}
        {/each}

        {#if sym.nestedTypes.length > 0}
          <div class="access-group">
            <h4 class="sub-h3">Nested Types ({sym.nestedTypes.length})</h4>
            <div class="guide-chips">
              {#each sym.nestedTypes as nt}
                <a class="badge badge-neutral mono" href={symbolHref(nt.symbolId)}>{nt.kind} {nt.name}</a>
              {/each}
            </div>
          </div>
        {/if}
      </div>
    </section>
  {/if}

  {#if sym.enumerators.length > 0}
    <section class="card" style="margin-bottom: 1.5rem;">
      <div class="card-header"><h2>Enumerators ({sym.enumerators.length})</h2></div>
      <table class="data-table">
        <thead>
          <tr><th>Name</th><th>Value (dec)</th><th>Value (hex)</th></tr>
        </thead>
        <tbody>
          {#each sym.enumerators as en}
            <tr>
              <td class="mono"><a href={symbolHref(en.symbolId)}>{en.name}</a></td>
              <td class="mono">{en.value ?? '—'}</td>
              <td class="mono faint">{en.value !== null ? `0x${(en.value >>> 0).toString(16)}` : '—'}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    </section>
  {/if}

  <section class="card">
    <div class="card-header">
      <h2>Where it is used ({sym.usedBy.length} file{sym.usedBy.length === 1 ? '' : 's'})</h2>
    </div>
    {#if sym.usedBy.length === 0}
      <p class="muted" style="padding: 1rem 1.5rem;">No referencing files recorded in parsed translation units.</p>
    {:else}
      <div style="overflow-x: auto;">
        <table class="data-table">
          <thead>
            <tr><th>Module</th><th>File</th><th>Count</th><th>Lines</th></tr>
          </thead>
          <tbody>
            {#each sym.usedBy.slice(0, 150) as u}
              <tr>
                <td><a class="badge badge-neutral mono" href={moduleHref(u.module)}>{u.module}</a></td>
                <td class="mono"><a href={fileHref(u.file, u.lines[0])}>{u.file}</a></td>
                <td>{u.count}</td>
                <td class="mono lines-cell">
                  {#each u.lines.slice(0, 10) as ln}
                    <a href={fileHref(u.file, ln)} class="line-pill">:{ln}</a>
                  {/each}
                  {#if u.lines.length > 10}<span class="faint">…</span>{/if}
                </td>
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    {/if}
  </section>
{/if}

<style>
  .badges {
    display: flex;
    flex-wrap: wrap;
    gap: 0.4rem;
  }
  .sym-title {
    margin: 0;
    font-size: var(--fs-h3);
    word-break: break-word;
  }
  .doc-block {
    margin-top: 1rem;
  }
  .loc-grid {
    display: grid;
    grid-template-columns: 120px minmax(0, 1fr);
    gap: 0.45rem 0.9rem;
    margin: 1rem 0 0;
    padding-top: 0.9rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
  }
  .loc-grid dt {
    color: var(--text-muted);
  }
  .loc-grid dd {
    margin: 0;
    overflow-wrap: anywhere;
  }
  .loc-grid dd.mono {
    font-size: var(--fs-sm);
  }
  .guide-chips {
    display: flex;
    flex-wrap: wrap;
    gap: 0.5rem;
  }
  .hier-lists {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 1rem 1.5rem;
    margin-top: 1rem;
  }
  @media (max-width: 800px) {
    .hier-lists {
      grid-template-columns: minmax(0, 1fr);
    }
  }
  .sub-h3 {
    margin: 0.6rem 0 0.45rem;
    font-size: var(--fs-label);
    font-weight: 600;
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
    color: var(--text-muted);
  }
  .plain-list {
    list-style: none;
    padding: 0;
    margin: 0;
    font-size: var(--fs-sm);
    display: flex;
    flex-direction: column;
    gap: 0.35rem;
  }
  .access-group {
    margin-bottom: 1.4rem;
  }
  .access-group h3 {
    margin: 0 0 0.5rem;
  }
  .lines-cell {
    display: flex;
    flex-wrap: wrap;
    gap: 0.3rem;
  }
  .line-pill {
    font-size: var(--fs-xs);
    padding: 0.05rem 0.35rem;
    background: var(--bg-muted);
    border: 1px solid var(--border-soft);
  }
  .member-doc {
    font-family: var(--font-body);
    font-size: var(--fs-sm);
    margin-top: 0.2rem;
    white-space: pre-wrap;
    line-height: var(--lh-ui);
  }
</style>
