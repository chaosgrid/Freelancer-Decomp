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

<div class="breadcrumbs guide-crumbs" class:has-frame={hasFrameBlock}>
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

      <span class="eyebrow">Guide</span>
      <div style="display: flex; flex-wrap: wrap; gap: 0.4rem; margin: 0.6rem 0 0.9rem;">
        {#each guide.audience as a}
          <span class="badge badge-neutral">{a}</span>
        {/each}
        <span class="badge badge-neutral mono">{guide.sourcePath}</span>
      </div>

      <h1 class="guide-title">{guide.title}</h1>
      <p class="guide-summary">{guide.summary}</p>

      {#if guide.symbols.length > 0}
        <div class="sym-bar">
          <span class="eyebrow">Key symbols</span>
          {#each guide.symbols as s}
            <a class="chip" href={symbolHref(s.symbolId)}>{s.name}</a>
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
                <span class="mono excerpt-title">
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
                  <pre class="mono excerpt-plain">{blk.code}</pre>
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
                        <span class="eyebrow">Symbols</span>
                        {#each blk.symbols as s}
                          <a class="chip" href={symbolHref(s.symbolId)}>{s.name}</a>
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
  .guide-article,
  .guide-crumbs {
    max-width: 1000px;
    margin-left: auto;
    margin-right: auto;
  }
  .guide-crumbs.has-frame {
    max-width: none;
  }
  .guide-article > .card-body {
    padding: 1.75rem 2rem 2rem;
  }
  .guide-article.has-frame {
    max-width: none;
  }
  .guide-article.has-frame .md-prose {
    max-width: 920px;
  }
  @media (max-width: 640px) {
    .guide-article > .card-body {
      padding: 1.25rem 1rem 1.5rem;
    }
  }
  .guide-title {
    margin: 0 0 0.6rem;
    font-size: var(--fs-guide-h1);
  }
  .guide-summary {
    margin: 0 0 1.25rem;
    color: var(--text-lead);
    font-size: var(--fs-lead);
  }
  .sym-bar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem;
    padding: 0.8rem 1rem;
    background: var(--bg-muted);
    border: 1px solid var(--border-soft);
    margin-bottom: 1.5rem;
  }
  .sym-bar .eyebrow {
    margin-right: 0.4rem;
  }
  .md-prose {
    color: var(--text-lead);
    font-size: var(--fs-prose);
  }
  /* Heading levels differ by size and spacing first (more space above than below), weight
     second; h4 is upper case in the accent colour, so it does not read as bold body text. */
  .md-prose :global(h2) {
    margin: 2.6rem 0 0.8rem;
    padding-bottom: 0.45rem;
    border-bottom: 1px solid var(--border);
    font-size: var(--fs-guide-h2);
  }
  .md-prose :global(h3) {
    margin: 2.1rem 0 0.55rem;
    font-size: var(--fs-guide-h3);
    font-weight: 600;
  }
  .md-prose :global(h4) {
    margin: 1.7rem 0 0.4rem;
    font-size: var(--fs-guide-h4);
    font-weight: 600;
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
    color: var(--accent-text);
  }
  .md-prose :global(strong) {
    color: var(--text-heading);
  }
  .md-prose :global(p),
  .md-prose :global(li) {
    line-height: var(--lh-prose);
  }
  .md-prose :global(p) {
    margin: 0.75rem 0;
  }
  .md-prose :global(ul),
  .md-prose :global(ol) {
    padding-left: 1.4rem;
  }
  .md-prose :global(li::marker) {
    color: var(--amber);
  }
  .md-prose :global(blockquote) {
    margin: 1rem 0;
    padding: 0.6rem 1rem;
    border-left: 3px solid var(--amber);
    background: var(--bg-muted);
  }
  /* Inline code: a literal is an amber chip without a border; a name that links into the
     explorer is link-coloured and underlined, without a chip. Neither changes the line height. */
  .md-prose :global(code) {
    padding: 0.06em 0.3em;
    background: var(--code-literal-bg);
    color: var(--code-literal);
    font-size: 0.86em;
  }
  .md-prose :global(a:has(> code)) {
    color: var(--code-link);
    text-decoration: underline;
    text-decoration-thickness: 1px;
    text-underline-offset: 0.22em;
    text-decoration-color: color-mix(in srgb, currentColor 45%, transparent);
  }
  .md-prose :global(a:has(> code):hover) {
    color: var(--accent-strong);
    text-decoration-color: currentColor;
  }
  .md-prose :global(a code) {
    padding: 0;
    background: none;
    color: inherit;
  }
  .md-prose :global(pre) {
    padding: 1rem 1.1rem;
    background: var(--bg-code);
    border: 1px solid var(--border-soft);
    overflow-x: auto;
    font-size: var(--fs-sm);
    line-height: var(--lh-code);
  }
  .md-prose :global(pre code) {
    padding: 0;
    border: none;
    background: none;
    font-size: inherit;
  }
  .md-prose :global(table) {
    border-collapse: collapse;
    font-size: var(--fs-body);
    margin: 1rem 0;
  }
  .md-prose :global(th),
  .md-prose :global(td) {
    padding: 0.45rem 0.75rem;
    border: 1px solid var(--border-soft);
    text-align: left;
  }
  .md-prose :global(th) {
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-label);
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
    color: var(--text-muted);
    background: var(--bg-muted);
  }
  .md-prose :global(img) {
    max-width: 100%;
    height: auto;
    border: 1px solid var(--border);
    cursor: zoom-in;
    display: block;
    margin: 0.75rem 0;
  }
  .excerpt-box {
    margin: 1.25rem 0;
  }
  .excerpt-box .card-header {
    background: var(--bg-muted);
  }
  .excerpt-title {
    font-size: var(--fs-xs);
  }
  .excerpt-plain {
    padding: 0.75rem 1rem;
    margin: 0;
    font-size: var(--fs-sm);
  }
  .excerpt-cap {
    padding: 0.5rem 1rem;
    font-size: var(--fs-sm);
    border-bottom: 1px solid var(--border-soft);
  }
  .media-box {
    margin: 1.4rem 0;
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
    display: block;
  }
  .media-meta {
    padding: 0.7rem 1rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-body);
    display: flex;
    flex-direction: column;
    gap: 0.55rem;
  }
  .media-caption {
    color: var(--text);
    line-height: var(--lh-ui);
  }
  .media-links {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.45rem;
    font-size: var(--fs-sm);
  }
  .media-recipe {
    margin-left: auto;
  }
  .media-recipe code {
    padding: 0.08rem 0.3rem;
    background: var(--bg-elev);
  }
  .lightbox-backdrop {
    position: fixed;
    inset: 0;
    z-index: 200;
    background: rgba(3, 7, 14, 0.88);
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
  }
  .lightbox-img {
    max-width: 100%;
    max-height: calc(92vh - 5rem);
    object-fit: contain;
    border: 1px solid var(--border);
    box-shadow: 0 12px 36px rgba(0, 0, 0, 0.5);
  }
  .lightbox-caption {
    color: #f1f5f9;
    font-size: var(--fs-body);
    text-align: center;
    max-width: 820px;
  }
</style>
