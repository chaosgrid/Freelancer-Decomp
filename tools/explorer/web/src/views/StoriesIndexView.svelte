<script lang="ts">
  import { loadStoriesIndex } from '../lib/data';
  import { storyHref } from '../lib/router';
  import type { StoryIndex } from '../lib/types';

  let index = $state<StoryIndex | null>(null);
  let error = $state<string | null>(null);
  let audienceFilter = $state('all');

  $effect(() => {
    loadStoriesIndex()
      .then((d) => { index = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  let filtered = $derived(
    index
      ? index.stories.filter(
          (s) => audienceFilter === 'all' || s.audience.includes(audienceFilter)
        )
      : []
  );
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <span>Stories</span>
</div>

<section class="card" style="margin-bottom: 1rem;">
  <div class="card-body">
    <div style="display:flex; justify-content: space-between; align-items: center; gap: 1rem; flex-wrap: wrap;">
      <div>
        <h1 style="margin: 0 0 0.25rem; font-size: 1.3rem;">Architecture Stories</h1>
        <p class="muted" style="margin: 0;">
          Written articles explaining how Freelancer's subsystems work, backed by build-validated symbol links, live source excerpts, and anchored Mermaid diagrams.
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
  <p class="muted">Loading stories…</p>
{:else if filtered.length === 0}
  <div class="card card-body muted">No stories match the current filter.</div>
{:else}
  <div class="story-grid">
    {#each filtered as st}
      <a class="card story-card" href={storyHref(st.slug)}>
        <div class="card-body">
          <div style="display: flex; flex-wrap: wrap; gap: 0.35rem; margin-bottom: 0.45rem;">
            {#if st.pipelineTest}
              <span class="badge badge-tp">Pipeline Test Fixture</span>
            {/if}
            {#each st.audience as a}
              <span class="badge badge-neutral">{a}</span>
            {/each}
            <span class="badge badge-dll">{st.symbolCount} validated symbols</span>
          </div>
          <h2 style="margin: 0 0 0.35rem; font-size: 1.05rem;">{st.title}</h2>
          <p class="muted" style="margin: 0 0 0.6rem; font-size: 0.86rem;">{st.summary}</p>
          <div style="display: flex; flex-wrap: wrap; gap: 0.3rem;">
            {#each st.symbols as sym}
              <span class="badge badge-neutral mono">{sym}</span>
            {/each}
          </div>
        </div>
      </a>
    {/each}
  </div>
{/if}

<style>
  .story-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(360px, 1fr));
    gap: 1rem;
  }
  .story-card {
    display: block;
    color: var(--text);
    transition: border-color 0.15s ease;
  }
  .story-card:hover {
    text-decoration: none;
    border-color: var(--accent);
  }
</style>
