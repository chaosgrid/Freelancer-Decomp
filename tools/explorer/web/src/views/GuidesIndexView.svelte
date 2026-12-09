<script lang="ts">
  import { loadGuidesIndex } from '../lib/data';
  import { guideHref } from '../lib/router';
  import type { GuideIndex } from '../lib/types';

  let index = $state<GuideIndex | null>(null);
  let error = $state<string | null>(null);
  let audienceFilter = $state('all');

  $effect(() => {
    loadGuidesIndex()
      .then((d) => { index = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  let filtered = $derived(
    index
      ? index.guides.filter(
          (g) => audienceFilter === 'all' || g.audience.includes(audienceFilter)
        )
      : []
  );
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>Guides</span>
</div>

<section class="card" style="margin-bottom: 1.5rem;">
  <div class="card-body">
    <div style="display:flex; justify-content: space-between; align-items: flex-end; gap: 1rem 2rem; flex-wrap: wrap;">
      <div>
        <span class="eyebrow amber">Guides</span>
        <h1 class="page-title">Architecture Guides</h1>
        <p class="lead">
          Technical guides explaining how Freelancer's subsystems work, backed by build-validated symbol links, live source excerpts, anchored Mermaid diagrams, and media captures.
        </p>
      </div>
      <div style="display: flex; flex-wrap: wrap; gap: 8px;">
        {#each [['all', 'All audiences'], ['contributors', 'Contributors'], ['modders', 'Modders']] as [id, lbl]}
          <button class="btn" class:active={audienceFilter === id} onclick={() => { audienceFilter = id; }}>
            {lbl}
          </button>
        {/each}
      </div>
    </div>
  </div>
</section>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !index}
  <p class="muted">Loading guides…</p>
{:else if filtered.length === 0}
  <div class="card card-body muted">No guides match the current filter.</div>
{:else}
  <div class="guide-grid">
    {#each filtered as gd}
      <a class="card guide-card" href={guideHref(gd.slug)}>
        <div class="card-body">
          <span class="eyebrow">Guide</span>
          <div style="display: flex; flex-wrap: wrap; gap: 0.4rem; margin: 0.6rem 0 0.75rem;">
            {#if gd.pipelineTest}
              <span class="badge badge-tp">Pipeline Test Fixture</span>
            {/if}
            {#each gd.audience as a}
              <span class="badge badge-neutral">{a}</span>
            {/each}
            <span class="badge badge-dll">{gd.symbolCount} validated symbols</span>
          </div>
          <h2 class="guide-title">{gd.title}</h2>
          <p class="guide-summary">{gd.summary}</p>
          <div style="display: flex; flex-wrap: wrap; gap: 0.4rem;">
            {#each gd.symbols as sym}
              <span class="badge badge-neutral mono">{sym}</span>
            {/each}
          </div>
        </div>
      </a>
    {/each}
  </div>
{/if}

<style>
  .page-title {
    margin: 0.35rem 0 0.5rem;
    font-size: 40px;
    line-height: 1.05;
    text-transform: uppercase;
    letter-spacing: 0.02em;
  }
  .lead {
    margin: 0;
    max-width: 680px;
    color: var(--text-lead);
    font-size: 16px;
  }
  .guide-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, 380px), 1fr));
    gap: 1.5rem;
  }
  .guide-card {
    display: block;
    color: var(--text);
    transition: border-color 0.15s ease;
  }
  .guide-card:hover {
    text-decoration: none;
    color: var(--text);
    border-color: var(--accent);
  }
  .guide-title {
    margin: 0 0 0.5rem;
    font-size: 26px;
    letter-spacing: 0.03em;
  }
  .guide-card:hover .guide-title {
    color: var(--accent-strong);
  }
  .guide-summary {
    margin: 0 0 0.9rem;
    color: var(--text-lead);
    font-size: 14px;
  }
</style>
