<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import type { GuideMermaidAnchor } from '../lib/types';
  import { themeVar, type Theme } from '../lib/theme';
  import { fileHref, symbolHref } from '../lib/router';
  import { attachMiddleButtonPan } from '../lib/graph-pan';

  let {
    code,
    anchors,
    theme,
  }: {
    code: string;
    anchors: Record<string, GuideMermaidAnchor>;
    theme: Theme;
  } = $props();

  let containerEl: HTMLDivElement | undefined = $state();
  let errorMsg = $state<string | null>(null);
  let seq = 0;
  // Diagrams render at their natural size (node text at the body text size). A diagram wider
  // than the column scrolls inside its frame; "Fit to width" scales it down instead.
  let overflowing = $state(false);
  let fitToWidth = $state(false);
  let anchorCount = $derived(Object.keys(anchors).length);

  function measure() {
    if (!containerEl) return;
    const svgEl = containerEl.querySelector('svg');
    const naturalWidth = svgEl?.viewBox.baseVal?.width ?? 0;
    overflowing = naturalWidth > containerEl.clientWidth - 32;
  }

  function sizeNaturally(svgEl: SVGSVGElement) {
    const box = svgEl.viewBox.baseVal;
    if (!box || box.width === 0) return;
    svgEl.setAttribute('width', String(Math.ceil(box.width)));
    svgEl.setAttribute('height', String(Math.ceil(box.height)));
    svgEl.style.removeProperty('max-width');
  }

  async function renderDiagram() {
    if (!containerEl) return;
    errorMsg = null;
    try {
      const { default: mermaid } = await import('mermaid');
      // Colours come from the theme variables (hex values, which Mermaid needs to derive shades).
      const c = (name: string, fallback: string) => themeVar(name, fallback);
      mermaid.initialize({
        startOnLoad: false,
        securityLevel: 'loose',
        theme: 'base',
        darkMode: theme === 'dark',
        fontFamily: themeVar('--font-mono', 'monospace'),
        themeVariables: {
          darkMode: theme === 'dark',
          background: c('--graph-bg', '#070d18'),
          fontFamily: themeVar('--font-mono', 'monospace'),
          fontSize: themeVar('--fs-body', '14px'),
          primaryColor: c('--graph-node', '#0d1626'),
          primaryBorderColor: c('--graph-dll', '#5cc8ff'),
          primaryTextColor: c('--graph-node-text', '#dbe7f5'),
          secondaryColor: c('--graph-exe-bg', '#2a2214'),
          secondaryBorderColor: c('--graph-exe', '#ffb347'),
          secondaryTextColor: c('--graph-node-text', '#dbe7f5'),
          tertiaryColor: c('--graph-group-bg', '#0a1322'),
          tertiaryBorderColor: c('--graph-group-border', '#1d3350'),
          tertiaryTextColor: c('--graph-node-text', '#dbe7f5'),
          mainBkg: c('--graph-node', '#0d1626'),
          nodeBorder: c('--graph-dll', '#5cc8ff'),
          clusterBkg: c('--graph-group-bg', '#0a1322'),
          clusterBorder: c('--graph-group-border', '#1d3350'),
          titleColor: c('--graph-node-text', '#dbe7f5'),
          lineColor: c('--graph-edge-runtime', '#2b8fd0'),
          textColor: c('--graph-node-text', '#dbe7f5'),
          edgeLabelBackground: c('--graph-bg', '#070d18'),
          noteBkgColor: c('--graph-exe-bg', '#2a2214'),
          noteBorderColor: c('--graph-exe', '#ffb347'),
          noteTextColor: c('--graph-node-text', '#dbe7f5'),
          actorBkg: c('--graph-node', '#0d1626'),
          actorBorder: c('--graph-dll', '#5cc8ff'),
          actorTextColor: c('--graph-node-text', '#dbe7f5'),
          actorLineColor: c('--graph-edge', '#3a5577'),
          signalColor: c('--graph-node-text', '#dbe7f5'),
          signalTextColor: c('--graph-node-text', '#dbe7f5'),
          labelBoxBkgColor: c('--graph-node', '#0d1626'),
          labelBoxBorderColor: c('--graph-dll', '#5cc8ff'),
          labelTextColor: c('--graph-node-text', '#dbe7f5'),
          loopTextColor: c('--graph-node-text', '#dbe7f5'),
          activationBkgColor: c('--graph-current-bg', '#123a55'),
          activationBorderColor: c('--graph-dll', '#5cc8ff'),
          sequenceNumberColor: c('--graph-bg', '#070d18'),
        },
      });
      seq += 1;
      const renderId = `mmd-${seq}-${Math.random().toString(36).slice(2, 7)}`;
      const { svg } = await mermaid.render(renderId, code);
      containerEl.innerHTML = svg;

      // Bind clickable links onto anchored Mermaid nodes
      const svgEl = containerEl.querySelector('svg');
      if (svgEl) {
        sizeNaturally(svgEl);
        for (const [nodeId, anchor] of Object.entries(anchors)) {
          const href = anchor.kind === 'symbol' ? symbolHref(anchor.target) : fileHref(anchor.target);
          // Mermaid flowchart nodes have id like "flowchart-<nodeId>-<num>" or data-id="<nodeId>"
          const candidates = svgEl.querySelectorAll(
            `g.node[id^="flowchart-${CSS.escape(nodeId)}-"], g.node[data-id="${CSS.escape(nodeId)}"], g[id="${CSS.escape(nodeId)}"]`
          );
          candidates.forEach((el) => {
            const g = el as SVGGElement;
            g.style.cursor = 'pointer';
            g.classList.add('mmd-anchored-node');
            const titleEl = document.createElementNS('http://www.w3.org/2000/svg', 'title');
            titleEl.textContent = `${anchor.name} (${anchor.module || anchor.kind}) — click to open`;
            g.appendChild(titleEl);
            g.addEventListener('click', (e) => {
              e.preventDefault();
              window.location.hash = href;
            });
          });
        }
      }
      measure();
    } catch (err) {
      errorMsg = err instanceof Error ? err.message : String(err);
    }
  }

  let resizeObserver: ResizeObserver | null = null;
  let detachMiddleButtonPan: (() => void) | null = null;

  onMount(() => {
    if (!containerEl) return;
    const canvas = containerEl;
    resizeObserver = new ResizeObserver(measure);
    resizeObserver.observe(canvas);
    detachMiddleButtonPan = attachMiddleButtonPan(canvas, (dx, dy) => {
      canvas.scrollLeft -= dx;
      canvas.scrollTop -= dy;
    });
  });

  onDestroy(() => {
    resizeObserver?.disconnect();
    resizeObserver = null;
    detachMiddleButtonPan?.();
    detachMiddleButtonPan = null;
  });

  $effect(() => {
    void code;
    void anchors;
    void theme;
    renderDiagram();
  });
</script>

<div class="mmd-card card">
  {#if errorMsg}
    <div class="notice-banner">Diagram render error: {errorMsg}</div>
  {/if}
  {#if overflowing}
    <div class="mmd-bar">
      <span class="mmd-hint">
        {#if fitToWidth}
          Scaled down to the column width.
        {:else}
          Wider than the column: scroll sideways (Shift + wheel) or drag with the middle mouse button.
        {/if}
      </span>
      <button class="btn mmd-fit" onclick={() => { fitToWidth = !fitToWidth; }}>
        {fitToWidth ? 'Actual size' : 'Fit to width'}
      </button>
    </div>
  {/if}
  <div class="mmd-canvas" class:fit={fitToWidth} bind:this={containerEl}></div>
  {#if anchorCount > 0}
    <details class="mmd-anchors">
      <summary>Linked nodes ({anchorCount})</summary>
      <div class="mmd-anchor-list">
        {#each Object.entries(anchors) as [, anc]}
          <a href={anc.kind === 'symbol' ? symbolHref(anc.target) : fileHref(anc.target)}>{anc.name}</a>
        {/each}
      </div>
    </details>
  {/if}
</div>

<style>
  .mmd-card {
    margin: 1.25rem 0;
  }
  .mmd-bar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 0.75rem;
    padding: 0.35rem 0.5rem 0.35rem 1rem;
    border-bottom: 1px solid var(--border-soft);
    font-size: var(--fs-xs);
    color: var(--text-muted);
  }
  .mmd-fit {
    min-height: 28px;
    padding: 0 0.6rem;
    font-size: var(--fs-xs);
  }
  .mmd-canvas {
    padding: 1rem;
    overflow-x: auto;
    background: var(--graph-bg);
  }
  .mmd-canvas :global(svg) {
    display: block;
    margin: 0 auto;
    max-width: none;
  }
  .mmd-canvas.fit :global(svg) {
    max-width: 100%;
    height: auto;
  }
  .mmd-canvas :global(.mmd-anchored-node:hover rect),
  .mmd-canvas :global(.mmd-anchored-node:hover polygon) {
    stroke: var(--amber) !important;
    stroke-width: 2.5px !important;
  }
  .mmd-anchors {
    padding: 0.4rem 1rem;
    border-top: 1px solid var(--border-soft);
    font-size: var(--fs-xs);
  }
  .mmd-anchors summary {
    color: var(--text-muted);
    font-family: var(--font-display);
    font-weight: 600;
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
  }
  .mmd-anchor-list {
    display: flex;
    flex-wrap: wrap;
    gap: 0.2rem 1rem;
    padding: 0.4rem 0 0.2rem;
    font-family: var(--font-mono);
  }
</style>
