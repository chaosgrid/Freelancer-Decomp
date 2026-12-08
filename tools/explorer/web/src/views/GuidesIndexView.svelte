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

<section class="card" style="margin-bottom: 1rem;">
  <div class="card-body">
    <div style="display:flex; justify-content: space-between; align-items: center; gap: 1rem; flex-wrap: wrap;">
      <div>
        <h1 style="margin: 0 0 0.25rem; font-size: 1.3rem;">Architecture Guides</h1>
        <p class="muted" style="margin: 0;">
          Technical guides explaining how Freelancer's subsystems work, backed by build-validated symbol links, live source excerpts, anchored Mermaid diagrams, and media captures.
        </p>
      </div>
      <div style="display: flex; gap: 0.35rem;">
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
          <div style="display: flex; flex-wrap: wrap; gap: 0.35rem; margin-bottom: 0.45rem;">
            {#if gd.pipelineTest}
              <span class="badge badge-tp">Pipeline Test Fixture</span>
            {/if}
            {#each gd.audience as a}
              <span class="badge badge-neutral">{a}</span>
            {/each}
            <span class="badge badge-dll">{gd.symbolCount} validated symbols</span>
          </div>
          <h2 style="margin: 0 0 0.35rem; font-size: 1.05rem;">{gd.title}</h2>
          <p class="muted" style="margin: 0 0 0.6rem; font-size: 0.86rem;">{gd.summary}</p>
          <div style="display: flex; flex-wrap: wrap; gap: 0.3rem;">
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
  .guide-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(360px, 1fr));
    gap: 1rem;
  }
  .guide-card {
    display: block;
    color: var(--text);
    transition: border-color 0.15s ease;
  }
  .guide-card:hover {
    text-decoration: none;
    border-color: var(--accent);
  }
</style>
