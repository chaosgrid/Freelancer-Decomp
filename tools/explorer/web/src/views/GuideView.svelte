<script lang="ts">
  import { marked } from 'marked';
  import FrameViewer from '../components/FrameViewer.svelte';
  import MermaidDiagram from '../components/MermaidDiagram.svelte';
  import { loadGuideDetail } from '../lib/data';
  import { highlightCppLines } from '../lib/highlight';
  import { fileHref, symbolHref } from '../lib/router';
  import type { GuideDetail } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    slug,
    theme,
  }: {
    slug: string;
    theme: Theme;
  } = $props();

  let guide = $state<GuideDetail | null>(null);
  let excerptHtml = $state<Record<number, string[]>>({});
  let error = $state<string | null>(null);
  let lightbox = $state<{ src: string; alt: string; caption?: string } | null>(null);
  let hasFrameBlock = $derived(guide?.blocks.some((b) => b.type === 'frame') ?? false);

  $effect(() => {
    guide = null;
    excerptHtml = {};
    error = null;
    lightbox = null;
    loadGuideDetail(slug)
      .then((d) => { guide = d; })
      .catch((e) => { error = e instanceof Error ? e.message : String(e); });
  });

  $effect(() => {
    const gd = guide;
    const t = theme;
    if (!gd) return;
    gd.blocks.forEach((blk, idx) => {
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

  function onProseClick(e: MouseEvent) {
    const target = e.target as HTMLElement | null;
    if (target && target.tagName === 'IMG') {
      const img = target as HTMLImageElement;
      const src = img.getAttribute('src');
      if (src) {
        lightbox = {
          src,
          alt: img.alt || 'Guide illustration',
          caption: img.alt || undefined,
        };
      }
    }
  }
</script>

<svelte:window
  onkeydown={(e) => {
    if (e.key === 'Escape' && lightbox) {
      lightbox = null;
    }
  }}
/>

<div class="breadcrumbs">
  <a href="#/overview">Architecture</a>
  <span class="sep">/</span>
  <a href="#/guides">Guides</a>
  <span class="sep">/</span>
  <span>{guide?.title ?? slug}</span>
</div>

{#if error}
  <div class="notice-banner">{error}</div>
{:else if !guide}
  <p class="muted">Loading guide…</p>
{:else}
  <article class="guide-article card" class:has-frame={hasFrameBlock}>
    <div class="card-body">
      {#if guide.pipelineTest}
        <div class="notice-banner">
          <strong>Pipeline Test Fixture:</strong> This article exercises the guide format, symbol validation, live code excerpts, media embeds, and anchored Mermaid diagrams for Phase 1. It will be replaced when Phase 2 guides are written.
        </div>
      {/if}

      <div style="display: flex; flex-wrap: wrap; gap: 0.35rem; margin-bottom: 0.5rem;">
        {#each guide.audience as a}
          <span class="badge badge-neutral">{a}</span>
        {/each}
        <span class="badge badge-neutral mono">{guide.sourcePath}</span>
      </div>

      <h1 style="margin: 0 0 0.4rem; font-size: 1.5rem;">{guide.title}</h1>
      <p class="muted" style="margin: 0 0 1rem; font-size: 0.95rem;">{guide.summary}</p>

      {#if guide.symbols.length > 0}
        <div class="sym-bar">
          <span class="faint">Key symbols:</span>
          {#each guide.symbols as s}
            <a class="badge badge-dll mono" href={symbolHref(s.symbolId)}>{s.name}</a>
          {/each}
        </div>
      {/if}

      <div class="guide-body">
        {#each guide.blocks as blk, idx}
          {#if blk.type === 'markdown'}
            <!-- svelte-ignore a11y_click_events_have_key_events -->
            <!-- svelte-ignore a11y_no_static_element_interactions -->
            <div class="md-prose" onclick={onProseClick}>{@html renderMd(blk.content)}</div>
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
          {:else if blk.type === 'media'}
            <figure class="media-box card">
              <div class="media-viewport">
                {#if blk.mediaKind === 'video'}
                  <video
                    class="guide-video"
                    src="./data/guides/{blk.src}"
                    autoplay
                    loop
                    muted
                    playsinline
                    controls
                    aria-label={blk.alt}
                  ></video>
                {:else}
                  <button
                    type="button"
                    class="media-zoom-btn"
                    title="Click to enlarge"
                    onclick={() => {
                      lightbox = {
                        src: `./data/guides/${blk.src}`,
                        alt: blk.alt,
                        caption: blk.caption,
                      };
                    }}
                  >
                    <img
                      class="guide-image"
                      src="./data/guides/{blk.src}"
                      alt={blk.alt}
                      loading="lazy"
                    />
                  </button>
                {/if}
              </div>
              {#if blk.caption || blk.symbols.length > 0 || blk.recipe}
                <figcaption class="media-meta">
                  {#if blk.caption}
                    <div class="media-caption">{blk.caption}</div>
                  {/if}
                  {#if blk.symbols.length > 0 || blk.recipe}
                    <div class="media-links">
                      {#if blk.symbols.length > 0}
                        <span class="faint">Symbols:</span>
                        {#each blk.symbols as s}
                          <a class="badge badge-dll mono" href={symbolHref(s.symbolId)}>{s.name}</a>
                        {/each}
                      {/if}
                      {#if blk.recipe}
                        <span class="media-recipe mono faint">
                          Capture recipe:
                          {#if blk.recipe.startsWith('src/')}
                            <a href={fileHref(blk.recipe)}>{blk.recipe}</a>
                          {:else}
                            <code>{blk.recipe}</code>
                          {/if}
                        </span>
                      {/if}
                    </div>
                  {/if}
                </figcaption>
              {/if}
            </figure>
          {:else if blk.type === 'frame'}
            <FrameViewer block={blk} {theme} />
          {/if}
        {/each}
      </div>
    </div>
  </article>
{/if}

{#if lightbox}
  <!-- svelte-ignore a11y_click_events_have_key_events -->
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div
    class="lightbox-backdrop"
    role="dialog"
    aria-modal="true"
    aria-label={lightbox.alt}
    tabindex="-1"
    onclick={(e) => {
      if (e.target === e.currentTarget) lightbox = null;
    }}
  >
    <div class="lightbox-content">
      <button
        type="button"
        class="btn lightbox-close"
        onclick={() => { lightbox = null; }}
        aria-label="Close enlarged image"
      >
        ✕ Close
      </button>
      <img class="lightbox-img" src={lightbox.src} alt={lightbox.alt} />
      {#if lightbox.caption}
        <div class="lightbox-caption">{lightbox.caption}</div>
      {/if}
    </div>
  </div>
{/if}

<style>
  .guide-article {
    max-width: 980px;
    margin: 0 auto;
  }
  .guide-article.has-frame {
    max-width: 1280px;
  }
  .guide-article.has-frame .md-prose {
    max-width: 920px;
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
  .md-prose :global(img) {
    max-width: 100%;
    height: auto;
    border-radius: 6px;
    border: 1px solid var(--border);
    cursor: zoom-in;
    display: block;
    margin: 0.75rem 0;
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
  .media-box {
    margin: 1.15rem 0;
    overflow: hidden;
  }
  .media-viewport {
    background: var(--graph-bg);
    display: flex;
    justify-content: center;
    align-items: center;
    padding: 0.75rem;
  }
  .media-zoom-btn {
    border: none;
    background: transparent;
    padding: 0;
    margin: 0;
    cursor: zoom-in;
    display: inline-flex;
    max-width: 100%;
  }
  .guide-image,
  .guide-video {
    max-width: 100%;
    max-height: 540px;
    height: auto;
    border-radius: 4px;
    display: block;
  }
  .media-meta {
    padding: 0.6rem 0.9rem;
    border-top: 1px solid var(--border);
    background: var(--bg-muted);
    font-size: 0.83rem;
    display: flex;
    flex-direction: column;
    gap: 0.45rem;
  }
  .media-caption {
    color: var(--text);
    line-height: 1.45;
  }
  .media-links {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.35rem;
    font-size: 0.78rem;
  }
  .media-recipe {
    margin-left: auto;
  }
  .media-recipe code {
    padding: 0.08rem 0.3rem;
    border-radius: 4px;
    background: var(--bg-elev);
  }
  .lightbox-backdrop {
    position: fixed;
    inset: 0;
    z-index: 200;
    background: rgba(0, 0, 0, 0.82);
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 1.5rem;
  }
  .lightbox-content {
    position: relative;
    max-width: min(94vw, 1400px);
    max-height: 92vh;
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 0.6rem;
  }
  .lightbox-close {
    align-self: flex-end;
    background: var(--bg-elev);
  }
  .lightbox-img {
    max-width: 100%;
    max-height: calc(92vh - 5rem);
    object-fit: contain;
    border-radius: 6px;
    box-shadow: 0 12px 36px rgba(0, 0, 0, 0.5);
  }
  .lightbox-caption {
    color: #f1f5f9;
    font-size: 0.88rem;
    text-align: center;
    max-width: 820px;
  }
</style>
