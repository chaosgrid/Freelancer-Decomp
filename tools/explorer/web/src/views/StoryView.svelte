<script lang="ts">
  import { marked } from 'marked';
  import MermaidDiagram from '../components/MermaidDiagram.svelte';
  import { loadStoryDetail } from '../lib/data';
  import { highlightCppLines } from '../lib/highlight';
  import { fileHref, symbolHref } from '../lib/router';
  import type { StoryDetail } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    slug,
    theme,
  }: {
    slug: string;
    theme: Theme;
  } = $props();

  let story = $state<StoryDetail | null>(null);
  let excerptHtml = $state<Record<number, string[]>>({});
  let error = $state<string | null>(null);

  $effect(() => {
    story = null;
    excerptHtml = {};
    error = null;
    loadStoryDetail(slug)
      .then((d) => { story = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  $effect(() => {
    const st = story;
    const t = theme;
    if (!st) return;
    st.blocks.forEach((blk, idx) => {
      if (blk.type === 'excerpt') {
        highlightCppLines(blk.code, t, undefined, blk.startLine).then((lines) => {
          excerptHtml = { ...excerptHtml, [idx]: lines };
        });
      }
    });
  });

  function renderMd(content: string): string {
    return marked.parse(content, { async: false }) as string;
  }
</script>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <a href="#/stories">Stories</a>
  <span class="sep">/</span>
  <span>{story?.title ?? slug}</span>
</div>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !story}
  <p class="muted">Loading story…</p>
{:else}
  <article class="story-article card">
    <div class="card-body">
      {#if story.pipelineTest}
        <div class="notice-banner">
          <strong>Pipeline Test Fixture:</strong> This article exercises the story format, symbol validation, live code excerpts, and anchored Mermaid diagrams for Phase 1. It will be replaced when Phase 2 articles are written.
        </div>
      {/if}

      <div style="display: flex; flex-wrap: wrap; gap: 0.35rem; margin-bottom: 0.5rem;">
        {#each story.audience as a}
          <span class="badge badge-neutral">{a}</span>
        {/each}
        <span class="badge badge-neutral mono">{story.sourcePath}</span>
      </div>

      <h1 style="margin: 0 0 0.4rem; font-size: 1.5rem;">{story.title}</h1>
      <p class="muted" style="margin: 0 0 1rem; font-size: 0.95rem;">{story.summary}</p>

      {#if story.symbols.length > 0}
        <div class="sym-bar">
          <span class="faint">Key symbols:</span>
          {#each story.symbols as s}
            <a class="badge badge-dll mono" href={symbolHref(s.symbolId)}>{s.name}</a>
          {/each}
        </div>
      {/if}

      <div class="story-body">
        {#each story.blocks as blk, idx}
          {#if blk.type === 'markdown'}
            <div class="md-prose">{@html renderMd(blk.content)}</div>
          {:else if blk.type === 'mermaid'}
            <MermaidDiagram code={blk.code} anchors={blk.anchors} {theme} />
          {:else if blk.type === 'excerpt'}
            <div class="excerpt-box card">
              <div class="card-header">
                <span class="mono" style="font-size: 0.82rem;">
                  {#if blk.symbolId}
                    <a href={symbolHref(blk.symbolId)}><strong>{blk.symbolName}</strong></a>
                  {:else}
                    <strong>{blk.symbolName}</strong>
                  {/if}
                  <span class="faint"> — {blk.file}:{blk.startLine}–{blk.endLine}</span>
                </span>
                <a class="btn" href={fileHref(blk.file, blk.startLine, blk.endLine)}>Open in file →</a>
              </div>
              {#if blk.caption}
                <div class="excerpt-cap muted">{blk.caption}</div>
              {/if}
              <div style="overflow-x: auto;">
                {#if excerptHtml[idx]}
                  <table class="code-table">
                    <tbody>
                      {#each excerptHtml[idx] as html, li}
                        <tr>
                          <td class="ln">{blk.startLine + li}</td>
                          <td class="code-line">{@html html || ' '}</td>
                        </tr>
                      {/each}
                    </tbody>
                  </table>
                {:else}
                  <pre class="mono" style="padding: 0.75rem; margin: 0;">{blk.code}</pre>
                {/if}
              </div>
            </div>
          {/if}
        {/each}
      </div>
    </div>
  </article>
{/if}

<style>
  .story-article {
    max-width: 980px;
    margin: 0 auto;
  }
  .sym-bar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.4rem;
    padding: 0.6rem 0.75rem;
    background: var(--bg-muted);
    border-radius: 6px;
    margin-bottom: 1.25rem;
    font-size: 0.82rem;
  }
  .md-prose :global(h2) {
    margin: 1.5rem 0 0.5rem;
    padding-bottom: 0.25rem;
    border-bottom: 1px solid var(--border);
    font-size: 1.15rem;
  }
  .md-prose :global(p) {
    margin: 0.65rem 0;
    line-height: 1.65;
  }
  .md-prose :global(blockquote) {
    margin: 0.75rem 0;
    padding: 0.5rem 0.9rem;
    border-left: 3px solid var(--accent);
    background: var(--bg-muted);
    border-radius: 0 6px 6px 0;
  }
  .md-prose :global(code) {
    padding: 0.1rem 0.32rem;
    border-radius: 4px;
    background: var(--bg-muted);
    font-size: 0.85em;
  }
  .excerpt-box {
    margin: 1rem 0;
    overflow: hidden;
  }
  .excerpt-cap {
    padding: 0.4rem 0.9rem;
    font-size: 0.8rem;
    border-bottom: 1px solid var(--border);
    background: var(--bg-muted);
  }
</style>
